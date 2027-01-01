/*
 * The TeraScale pixel shader 2.0 translator (src\chipsets\ati\terascale\
 * ts_ps20.c) and the Evergreen words made from its list: each program run
 * in the shader core model (ts_sim.c) and held to the reference interpreter
 * (src\display32\d3d\d3d_shader9_ref.c). Step 2 of docs\plans\
 * ati-terascale-dx9.md.
 *
 * The named programs are test_vi_ps20.c's, which hands each one here as it
 * runs it. One the translator does not take must be refused; which those
 * are is worked out here from the program, so a refusal that should not be
 * is a failure and not a skipped case. This file adds random programs and
 * the limits.
 *
 * What it cannot show is the hardware disagreeing with the model: that waits
 * for the probe and the card.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ga102_ps20_check.h"
#include "ts_ps20_check.h"
#include "ts_sim.h"
#include "velocity9x/eg_3d.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/ts_ps20.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define PROGRAM_DWORDS 16384ul
/* Past this a random program's result is not compared: its rounding has
 * been magnified with it. */
#define WILD           1.0e4

static struct v9x_ts_program list;
static struct v9x_ts_sim quad_sim[V9X_SM_LANES];
#define sim quad_sim[0]
static v9x_u32 code[PROGRAM_DWORDS];
static v9x_u32 table[V9X_TS_PS30_TABLE_DWORDS];

static v9x_u32 programs;
static v9x_u32 refused;
static v9x_u32 most_words;
static v9x_u32 most_gprs;
static v9x_u32 most_slots;
static v9x_u32 most_clauses;

static v9x_ts_texel_fn sampled_with;
static v9x_u32 sampled_unbound;
static const char *sampler_wrong;
static v9x_u32 sampled_kind[16];     /* dcl's: 2 2D, 3 cube, 4 volume */

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* Asked of the bits: Open Watcom's `x < limit` is true for a NaN. */
static int finite(float value)
{
    return (as_bits(value) & 0x7f800000ul) != 0x7f800000ul;
}

static int near_to(float got, float want, float tolerance)
{
    double scale = fabs((double)want) > 1.0 ? fabs((double)want) : 1.0;

    if (as_bits(got) == as_bits(want)) {
        return 1;
    }
    return finite(got) && finite(want) &&
           fabs((double)got - (double)want) <= (double)tolerance * scale;
}

/* The sampler of the draw. The sampler's kind comes from the program's own
 * dcl. A cube's (sc / |2 ma| + 1.5, tc / |2 ma| + 1.5, face) is turned back
 * into a point on the cube, as test_ts_ps11.c's is. */
static void sim_sample(void *user, v9x_u32 unit, v9x_u32 normalised,
                       const float coords[4], float rgba[4])
{
    const struct v9x_ts_sim *lane = (const struct v9x_ts_sim *)user;
    v9x_u32 kind = unit < 16ul ? sampled_kind[unit] : 0ul;
    float bias = lane->biased != 0ul ? coords[3] : 0.0f;
    float d[3];
    float s;
    float t;

    /* test_vi_ps20.c's gradient_term, which tells the four apart. */
    if (lane->graded != 0ul) {
        bias = 0.3f * lane->gradients[0][0] + 0.5f * lane->gradients[0][1] +
               0.7f * lane->gradients[1][0] + 1.1f * lane->gradients[1][1];
    }
    if (unit > 15ul || (sampled_unbound & (1ul << unit)) != 0ul) {
        sampler_wrong = "a sampler with no texture sampled";
    }
    if (normalised != (kind == 3ul ? 0xful : kind == 4ul ? 7ul : 3ul)) {
        sampler_wrong = "coordinates not normalised";
    }
    if (kind == 3ul) {
        s = (coords[0] - 1.5f) * 2.0f;
        t = (coords[1] - 1.5f) * 2.0f;
        d[0] = d[1] = d[2] = 0.0f;
        switch ((long)floor((double)coords[2] + 0.5)) {
        case 0L: d[0] = 1.0f;  d[1] = -t;    d[2] = -s;    break;
        case 1L: d[0] = -1.0f; d[1] = -t;    d[2] = s;     break;
        case 2L: d[0] = s;     d[1] = 1.0f;  d[2] = t;     break;
        case 3L: d[0] = s;     d[1] = -1.0f; d[2] = -t;    break;
        case 4L: d[0] = s;     d[1] = -t;    d[2] = 1.0f;  break;
        case 5L: d[0] = -s;    d[1] = -t;    d[2] = -1.0f; break;
        default: sampler_wrong = "no such cube face"; break;
        }
        sampled_with(unit, 3ul, d, bias, rgba);
        return;
    }
    if ((kind != 4ul && coords[2] != 0.0f) ||
        (lane->biased == 0ul && coords[3] != 0.0f)) {
        sampler_wrong = "a coordinate the texture does not have";
    }
    sampled_with(unit, kind == 4ul ? 3ul : 2ul, coords, bias, rgba);
}

/* What is translated so far. */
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

static int scalar_op(v9x_u32 op)
{
    return op == V9X_TS_OP_RECIP || op == V9X_TS_OP_RSQ ||
           op == V9X_TS_OP_RSQ_CLAMPED || op == V9X_TS_OP_EXP ||
           op == V9X_TS_OP_LOG_CLAMPED || op == V9X_TS_OP_SIN ||
           op == V9X_TS_OP_COS;
}

/* What ts_ps11.h promises of every list, whichever encoder reads it. */
static const char *list_broken(void)
{
    const struct v9x_ts_slot *slot;
    const struct v9x_ts_clause *clause;
    long reg[3];
    long constant = -1l;
    v9x_u32 c;
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 group = 0ul;

    reg[0] = reg[1] = reg[2] = -1l;
    for (c = 0ul; c < list.clause_count; ++c) {
        clause = &list.clause[c];
        if (clause->type >= V9X_TS_CLAUSE_LOOP_START) {
            if (clause->count != 0u ||
                (clause->target == V9X_TS_NO_TARGET) !=
                    (clause->type == V9X_TS_CLAUSE_PUSH ||
                     clause->type == V9X_TS_CLAUSE_POP)) {
                return "flow control without its target";
            }
            continue;
        }
        if (clause->count == 0u || clause->length > V9X_TS_CLAUSE_SLOTS) {
            return "a clause empty or too long";
        }
        for (i = 0ul; clause->type == V9X_TS_CLAUSE_ALU && i < clause->count;
             ++i) {
            slot = &list.slot[clause->first + i];
            ++group;
            for (s = 0ul; s < 3ul; ++s) {
                if (slot->src[s].kind == V9X_TS_SRC_GPR) {
                    if (reg[s] != -1l && reg[s] != (long)slot->src[s].reg) {
                        return "two registers in one source position";
                    }
                    reg[s] = (long)slot->src[s].reg;
                } else if (slot->src[s].kind == V9X_TS_SRC_CONST) {
                    if (constant != -1l &&
                        constant != (long)slot->src[s].reg) {
                        return "two constants in one group";
                    }
                    constant = (long)slot->src[s].reg;
                    if (slot->src[s].reg >= clause->constants * 16u) {
                        return "a constant its clause did not lock";
                    }
                }
            }
            if (scalar_op(slot->op) && (group != 1ul || slot->last == 0u)) {
                return "a scalar instruction not alone";
            }
            if (slot->last != 0u) {
                group = 0ul;
                reg[0] = reg[1] = reg[2] = -1l;
                constant = -1l;
            }
        }
        if (group != 0ul) {
            return "a clause ends inside a group";
        }
    }
    return 0;
}

static void note_largest(v9x_u32 words)
{
    ++programs;
    most_words = words > most_words ? words : most_words;
    most_gprs = list.gprs > most_gprs ? list.gprs : most_gprs;
    most_slots = list.slot_count > most_slots ? list.slot_count : most_slots;
    most_clauses = list.clause_count > most_clauses ? list.clause_count
                                                    : most_clauses;
}

/* Input a of lane, in V9X_TS_PS20_PARAM_* numbers. A 3.0 program's are in the
 * quad by the register its dcl gives them. */
static float input_of(const V9X_SM_PROGRAM *program, const V9X_SM_QUAD *quad,
                      const struct v9x_ts_ps20_case *with, v9x_u32 lane,
                      v9x_u32 a, v9x_u32 c)
{
    v9x_u32 usage = a < V9X_TS_PS20_PARAM_TEXTURE ? 10ul : 5ul;
    v9x_u32 index = a < V9X_TS_PS20_PARAM_TEXTURE
                        ? a : a - V9X_TS_PS20_PARAM_TEXTURE;
    v9x_u32 i;

    if (a == V9X_TS_PS20_PARAM_FOG) {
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
    return a < V9X_TS_PS20_PARAM_TEXTURE ? quad->v[lane][index][c]
                                         : quad->t[lane][index][c];
}

/* A register the hardware loads before the program starts. */
static void preload(struct v9x_ts_sim *lane, v9x_u32 gpr, float x, float y,
                    float z, float w)
{
    v9x_u32 c;

    lane->r[gpr][0] = x;
    lane->r[gpr][1] = y;
    lane->r[gpr][2] = z;
    lane->r[gpr][3] = w;
    for (c = 0ul; c < 4ul; ++c) {
        lane->state[gpr][c] = 1u;           /* a value (ts_sim.c) */
    }
}

static unsigned int check_lane(const char *name, const V9X_SM_RESULT *result,
                               const struct v9x_ts_ps20_case *with,
                               v9x_u32 lane)
{
    const struct v9x_ts_sim *pixel = &quad_sim[lane];
    float want;
    v9x_u32 c;

    if (pixel->killed != ((result->killed >> lane) & 1ul)) {
        printf("FAIL ts_ps20 %s: pixel %lu killed %lu\n", name,
               (unsigned long)lane, (unsigned long)pixel->killed);
        return 1u;
    }
    if (pixel->killed != 0ul) {
        return 0u;
    }
    if (pixel->depth_exported != ((result->depth_written >> lane) & 1ul) ||
        (pixel->depth_exported != 0ul &&
         !near_to(pixel->depth, result->depth[lane], with->tolerance))) {
        printf("FAIL ts_ps20 %s: pixel %lu depth %g, interpreter %g\n", name,
               (unsigned long)lane, (double)pixel->depth,
               (double)result->depth[lane]);
        return 1u;
    }
    for (c = 0ul; c < 4ul; ++c) {
        want = result->oc[lane][0][c];
        if (with->fog != 0ul) {
            want = want < 0.0f ? 0.0f : want > 1.0f ? 1.0f : want;
            if (c < 3ul) {
                want = (want - with->fog_rgb[c]) * with->fog_factor[lane] +
                       with->fog_rgb[c];
            }
        }
        if (!near_to(pixel->colour[c], want, with->tolerance)) {
            printf("FAIL ts_ps20 %s: pixel %lu channel %lu: program %g, "
                   "interpreter %g\n", name, (unsigned long)lane,
                   (unsigned long)c, (double)pixel->colour[c], (double)want);
            return 1u;
        }
    }
    return 0u;
}

/* The quad's four pixels, together. */
static unsigned int check_quad(const char *name,
                               const V9X_SM_PROGRAM *program,
                               const V9X_SM_QUAD *quad,
                               const V9X_SM_RESULT *result,
                               const struct v9x_ts_ps20_case *with,
                               v9x_u32 words)
{
    struct v9x_ts_sim *pixel;
    v9x_u32 lane;
    v9x_u32 a;
    v9x_u32 c;

    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        pixel = &quad_sim[lane];
        v9x_ts_sim_reset(pixel, V9X_TS_SIM_PIXEL, list.gprs);
        pixel->params_in = list.input_count;
        for (a = 0ul; a < list.input_count; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                pixel->param_in[a][c] = input_of(program, quad, with, lane,
                                                 list.input[a], c);
            }
        }
        if (list.position != V9X_TS_NO_REGISTER) {
            preload(pixel, list.position, quad->pos[lane][0] + 0.5f,
                    quad->pos[lane][1] + 0.5f, 0.25f, 1.0f);
        }
        if (list.face != V9X_TS_NO_REGISTER) {
            preload(pixel, list.face, quad->face, 0.0f, 0.0f, 0.0f);
        }
        pixel->constants[0] = (const float *)table;
        pixel->constant_count[0] = v9x_ts_ps20_table_dwords(program) / 4ul;
        pixel->stack_entries = list.stack;
        pixel->sample = sim_sample;
        pixel->user = pixel;
    }
    sampler_wrong = 0;
    if (!v9x_ts_sim_run_quad(quad_sim, code, words)) {
        printf("FAIL ts_ps20 %s: the model stopped at dword %lu of %lu "
               "(%s)\n", name, (unsigned long)sim.error_at,
               (unsigned long)words, sim.error);
        return 1u;
    }
    if (sampler_wrong != 0) {
        printf("FAIL ts_ps20 %s: %s\n", name, sampler_wrong);
        return 1u;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        if (check_lane(name, result, with, lane) != 0u) {
            return 1u;
        }
    }
    return 0u;
}

/* texldl's level is the level, not something added to the quad's own: the
 * model's textures cannot tell, so the instructions must. */
static int levels_wrong(const V9X_SM_PROGRAM *program)
{
    v9x_u32 given = 0ul;
    v9x_u32 other = 0ul;
    v9x_u32 i;

    for (i = 0ul; i < program->count; ++i) {
        given |= program->inst[i].op == V9X_SM_OP_TEXLDL ? 1ul : 0ul;
        other |= program->inst[i].op == V9X_SM_OP_TEX ? 1ul : 0ul;
    }
    for (i = 0ul; i < list.fetch_count; ++i) {
        if ((list.fetch[i].op == V9X_TS_FETCH_SAMPLE_L && given == 0ul) ||
            (list.fetch[i].op == V9X_TS_FETCH_SAMPLE_LB && other == 0ul &&
             program->major == 3ul)) {
            return 1;
        }
    }
    return 0;
}

unsigned int v9x_ts_check_ps20(const char *name,
                               const V9X_SM_PROGRAM *program,
                               const V9X_SM_CONSTANTS *constants,
                               const V9X_SM_QUAD *quad,
                               const V9X_SM_RESULT *result,
                               const struct v9x_ts_ps20_case *with)
{
    struct v9x_ts_ps20_desc desc;
    const char *broken;
    v9x_status status;
    v9x_u32 words = 0ul;
    v9x_u32 c;

    desc.unbound = with->unbound;
    desc.fog = with->fog;
    desc.cube = constants->stages != 0 ? constants->stages->cube : 0ul;
    desc.projected = constants->stages != 0 ? constants->stages->projected
                                            : 0ul;
    desc.max1x = as_bits(constants->ps1x_max);
    status = v9x_ts_ps20_build(program, &desc, &list);
    if (!taken(program)) {
        ++refused;
        if (status != V9X_STATUS_UNSUPPORTED) {
            printf("FAIL ts_ps20 %s: status %lu, not refused\n", name,
                   (unsigned long)status);
            return 1u;
        }
        return 0u;
    }
    if (status != V9X_STATUS_OK) {
        printf("FAIL ts_ps20 %s: does not translate (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }
    broken = levels_wrong(program) ? "a level that is not the one given"
                                   : list_broken();
    if (broken != 0) {
        printf("FAIL ts_ps20 %s: %s\n", name, broken);
        return 1u;
    }
    status = v9x_eg_shader_from_ts(&list, code, PROGRAM_DWORDS, &words);
    if (status != V9X_STATUS_OK) {
        printf("FAIL ts_ps20 %s: does not encode (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }
    note_largest(words);

    /* The fog constant is the caller's; the ones nobody writes are junk. */
    memset(table, 0xcc, sizeof(table));
    v9x_ts_ps20_constants(program, constants->c, constants->c_count,
                          constants->stages, constants->i, constants->b,
                          list.constant_rows, table);
    /* The caller copies constant_rows of them and the fog row alone. */
    for (c = 4ul * list.constant_rows; c < sizeof(table) / sizeof(table[0]);
         ++c) {
        table[c] = 0xccccccccul;
    }
    for (c = 0ul; c < 3ul && with->fog != 0ul; ++c) {
        table[v9x_ts_ps20_table_fog(program) + c] =
            as_bits(with->fog_rgb[c]);
    }
    memset(sampled_kind, 0, sizeof(sampled_kind));
    for (c = 0ul; program->major == 1ul && c < 8ul; ++c) {
        sampled_kind[c] = (desc.cube & (1ul << c)) != 0ul ? 3ul : 2ul;
    }
    for (c = 0ul; c < program->count; ++c) {
        if (program->inst[c].op == V9X_SM_OP_DCL &&
            program->inst[c].dst.file == V9X_SM_FILE_SAMPLER) {
            sampled_kind[program->inst[c].dst.index] = program->inst[c].imm[2];
        }
    }
    sampled_with = with->texel;
    sampled_unbound = with->unbound;
    return check_quad(name, program, quad, result, with, words);
}

/* ---- Random programs ------------------------------------------------- */

static v9x_u32 seed;

static v9x_u32 pick(v9x_u32 count)
{
    seed = seed * 1664525ul + 1013904223ul;
    return ((seed >> 16) & 0x7ffful) % count;
}

/* -1 to 1. */
static float pick_float(void)
{
    return (float)pick(2001ul) / 1000.0f - 1.0f;
}

static v9x_u32 token[4096];
static v9x_u32 used;
static V9X_SM_INST parsed[768];

static void put(v9x_u32 value)
{
    if (used < sizeof(token) / sizeof(token[0])) {
        token[used++] = value;
    }
}

#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define SAT     0x00100000ul
#define NEGATE  0x01000000ul
#define XYZW    0xe4ul
#define PS_2_0  0xffff0200ul
#define END     0x0000fffful
#define RANDOM_TEMPS 5ul

static v9x_u32 live;        /* r registers written whole */
static int random_30;       /* making a ps_3_0: its files, and |x| */

/* Coordinate set n: t#, or under 3.0 v2 up. */
static v9x_u32 coordinates(v9x_u32 n, v9x_u32 swizzle)
{
    return random_30 ? SRC(V9X_SM_FILE_INPUT, n + 2ul, swizzle)
                     : SRC(V9X_SM_FILE_TEXTURE, n, swizzle);
}

/* A source: with exact, an input or a constant only, whose value both sides
 * hold bit for bit. */
static v9x_u32 pick_source(int exact)
{
    v9x_u32 modifier = pick(3ul) != 0ul ? 0ul :
                       random_30 ? (pick(2ul) == 0ul ? 11ul : 12ul) << 24
                                 : NEGATE;
    v9x_u32 swizzle = pick(3ul) == 0ul ? pick(256ul) : XYZW;
    v9x_u32 n;

    switch (pick(exact ? 3ul : 6ul)) {
    case 0ul:
        return SRC(V9X_SM_FILE_CONST, pick(random_30 ? 224ul : 32ul),
                   swizzle) | modifier;
    case 1ul:
        return coordinates(pick(8ul), swizzle) | modifier;
    case 2ul:
        return SRC(V9X_SM_FILE_INPUT, pick(2ul), swizzle) | modifier;
    default:
        n = pick(RANDOM_TEMPS);
        while ((live & (1ul << n)) == 0ul) {
            n = (n + 1ul) % RANDOM_TEMPS;
        }
        return SRC(V9X_SM_FILE_TEMP, n, swizzle) | modifier;
    }
}

/*
 * One instruction. frc and cmp jump, and so are asked only of values both
 * sides hold exactly; rcp, rsq, log, exp and pow, which can grow without
 * limit, always saturate.
 */
static void predicate(v9x_u32 op);

static void random_instruction(void)
{
    static const struct {
        v9x_u8 op;
        v9x_u8 sources;
        v9x_u8 mask;
        v9x_u8 kind;        /* 1 src0 exact, 2 saturate, 3 replicated */
    } forms[] = {
        { V9X_SM_OP_MOV, 1u, 15u, 0u }, { V9X_SM_OP_ADD, 2u, 15u, 0u },
        { V9X_SM_OP_SUB, 2u, 15u, 0u }, { V9X_SM_OP_MUL, 2u, 15u, 0u },
        { V9X_SM_OP_MAD, 3u, 15u, 0u }, { V9X_SM_OP_MIN, 2u, 15u, 0u },
        { V9X_SM_OP_MAX, 2u, 15u, 0u }, { V9X_SM_OP_LRP, 3u, 15u, 0u },
        { V9X_SM_OP_ABS, 1u, 15u, 0u }, { V9X_SM_OP_DP3, 2u, 15u, 0u },
        { V9X_SM_OP_DP4, 2u, 15u, 0u }, { V9X_SM_OP_CRS, 2u, 7u, 0u },
        { V9X_SM_OP_FRC, 1u, 15u, 1u }, { V9X_SM_OP_CMP, 3u, 15u, 1u },
        { V9X_SM_OP_RCP, 1u, 15u, 3u }, { V9X_SM_OP_RSQ, 1u, 15u, 3u },
        { V9X_SM_OP_EXP, 1u, 15u, 3u }, { V9X_SM_OP_LOG, 1u, 15u, 3u },
        { V9X_SM_OP_NRM, 1u, 15u, 2u }, { V9X_SM_OP_MAD, 3u, 15u, 0u }
    };
    v9x_u32 form = pick(sizeof(forms) / sizeof(forms[0]));
    v9x_u32 dst = pick(RANDOM_TEMPS);
    v9x_u32 mask = forms[form].mask;
    v9x_u32 kind = forms[form].kind;
    v9x_u32 source;
    v9x_u32 at;
    v9x_u32 s;

    /* Part of a register only once all of it was written. */
    if ((live & (1ul << dst)) != 0ul) {
        mask &= pick(15ul) + 1ul;
        mask = mask == 0ul ? 1ul : mask;
    } else if (mask != 15ul) {
        return;
    }
    put(OP(forms[form].op, forms[form].sources + 1ul));
    at = used;
    put(0ul);
    predicate(at - 1ul);
    for (s = 0ul; s < forms[form].sources; ++s) {
        source = pick_source(s == 0ul && (kind == 1ul || kind == 3ul));
        if (kind == 3ul) {
            source = (source & ~0x00ff0000ul) | ((pick(4ul) * 0x55ul) << 16);
        }
        put(source);
    }
    token[at] = DST(V9X_SM_FILE_TEMP, dst, mask) |
                (kind >= 2ul || pick(2ul) != 0ul ? SAT : 0ul);
    if (mask == 15ul) {
        live |= 1ul << dst;
    }
}

static void random_lookup(void)
{
    v9x_u32 dst = pick(RANDOM_TEMPS);

    /* texld, texldp (control 1) and texldb (2); one time in eight texkill
     * of a coordinate set instead, whose value both sides hold exactly. */
    if (pick(8ul) == 0ul) {
        put(OP(V9X_SM_OP_TEXKILL, 1ul));
        put(coordinates(6ul + pick(2ul), 0ul) | (15ul << 16));
        return;
    }
    if (random_30 && pick(3ul) == 0ul) {
        put(OP(V9X_SM_OP_TEXLDL, 3ul));
    } else {
        put(OP(V9X_SM_OP_TEX, 3ul) | (pick(3ul) << 16));
    }
    put(DST(V9X_SM_FILE_TEMP, dst, 15ul));
    /* Half of them of a register, r0 or the one they write: a lookup that
     * depends on an earlier one. */
    put(pick(2ul) == 0ul
            ? coordinates(pick(8ul), XYZW)
            : SRC(V9X_SM_FILE_TEMP, (live & (1ul << dst)) != 0ul ? dst : 0ul,
                  XYZW));
    put(SRC(V9X_SM_FILE_SAMPLER, pick(16ul),
            random_30 && pick(3ul) == 0ul ? pick(256ul) : XYZW));
    live |= 1ul << dst;
}

static void random_texel(v9x_u32 sampler, v9x_u32 count, const float *coords,
                         float bias, float rgba[4])
{
    double s = 0.3 * (double)sampler + (double)bias;
    v9x_u32 k;

    for (k = 0ul; k < count; ++k) {
        s += (double)coords[k] * (0.31 + 0.17 * (double)k);
    }
    for (k = 0ul; k < 4ul; ++k) {
        rgba[k] = (float)(0.5 + 0.45 * sin(s + 0.7 * (double)k));
    }
}

static int random_wild;
static v9x_u32 random_unbound;

static void random_interpreter_sample(void *user, const V9X_SM_TEXREQ *req,
                                      float rgba[4])
{
    float point[3];
    double big;
    v9x_u32 k;

    (void)user;
    if ((random_unbound & (1ul << req->sampler)) != 0ul) {
        rgba[0] = rgba[1] = rgba[2] = 0.0f;
        rgba[3] = 1.0f;
        return;
    }
    if (!finite(req->coord[0]) || !finite(req->coord[1]) ||
        fabs((double)req->coord[0]) > 100.0 ||
        fabs((double)req->coord[1]) > 100.0 ||
        (req->type != 2ul && (!finite(req->coord[2]) ||
                              fabs((double)req->coord[2]) > 100.0))) {
        random_wild = 1;
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
        return;
    }
    if (req->type == 3ul) {
        big = fabs((double)req->coord[0]);
        big = fabs((double)req->coord[1]) > big ? fabs((double)req->coord[1])
                                                : big;
        big = fabs((double)req->coord[2]) > big ? fabs((double)req->coord[2])
                                                : big;
        /* Of a near nothing direction, or one between two faces that
         * rounding can swap, the point is still the same: only the first
         * is not compared. */
        if (big < 0.001) {
            random_wild = 1;
            big = 1.0;
        }
        for (k = 0ul; k < 3ul; ++k) {
            point[k] = (float)((double)req->coord[k] / big);
        }
    }
    random_texel(req->sampler, req->type == 2ul ? 2ul : 3ul,
                 req->type == 3ul ? point : req->coord,
                 req->lod == V9X_SM_LOD_BIASED ||
                         req->lod == V9X_SM_LOD_EXPLICIT ? req->value :
                 req->lod == V9X_SM_LOD_GRADIENTS
                     ? 0.3f * req->ddx[0] + 0.5f * req->ddx[1] +
                           0.7f * req->ddy[0] + 1.1f * req->ddy[1] : 0.0f,
                 rgba);
}

/* s0 to s7 are 2D, s8 to s11 cubes, s12 to s15 volumes. */
static v9x_u32 sampler_kind(v9x_u32 n)
{
    return n < 8ul ? 2ul : n < 12ul ? 3ul : 4ul;
}

/* The declarations every program here starts with: t0-t7, v0, v1, s0-s15. */
static void put_declarations(void)
{
    v9x_u32 i;

    used = 0ul;
    put(PS_2_0);
    for (i = 0ul; i < 8ul; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul);
        put(DST(V9X_SM_FILE_TEXTURE, i, 15ul));
    }
    for (i = 0ul; i < 2ul; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul);
        put(DST(V9X_SM_FILE_INPUT, i, 15ul));
    }
    for (i = 0ul; i < 16ul; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul | (sampler_kind(i) << 27));
        put(DST(V9X_SM_FILE_SAMPLER, i, 15ul));
    }
}

/* What a 1.x program takes from the draw. */
static V9X_SM_STAGES hold_stages;
static float hold_max;

/* The program in token[], over random constants and inputs, against the
 * interpreter. 0 where the interpreter's own numbers grew too wild to
 * compare. */
static int hold(const char *name, v9x_u32 fog, v9x_u32 unbound)
{
    static float constants_c[V9X_TS_PS30_CONSTS][4];
    static V9X_SM_QUAD quad;
    static V9X_SM_RESULT result;
    V9X_SM_CONSTANTS constants;
    V9X_SM_PROGRAM program;
    struct v9x_ts_ps20_case with;
    v9x_u32 count = random_30 ? V9X_TS_PS30_CONSTS : 32ul;
    v9x_u32 where;
    v9x_u32 i;
    v9x_u32 k;
    v9x_u32 c;

    memset(&program, 0, sizeof(program));
    program.inst = parsed;
    program.room = (v9x_u32)(sizeof(parsed) / sizeof(parsed[0]));
    if (v9x_sm_parse(token, used, &program, &where) != V9X_SM_OK) {
        printf("FAIL ts_ps20 %s: does not parse at %lu\n", name,
               (unsigned long)where);
        ++failures;
        return 1;
    }
    for (k = 0ul; k < count; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            constants_c[k][c] = pick_float();
        }
    }
    memset(&constants, 0, sizeof(constants));
    constants.c = (const float (*)[4])constants_c;
    constants.c_count = count;
    for (k = 0ul; random_30 && k < 16ul; ++k) {
        /* As many as three turns, aL from 0 to 2. */
        constants.i[k][0] = (v9x_s32)pick(5ul) - 1l;
        constants.i[k][1] = (v9x_s32)pick(3ul);
        constants.i[k][2] = 1l;
        constants.b[k] = pick(2ul);
    }
    constants.stages = &hold_stages;
    constants.ps1x_max = hold_max;
    memset(&quad, 0, sizeof(quad));
    memset(&result, 0, sizeof(result));
    for (i = 0ul; i < V9X_SM_LANES; ++i) {
        for (c = 0ul; c < 4ul; ++c) {
            for (k = 0ul; k < 2ul; ++k) {
                quad.v[i][k][c] = pick_float();
            }
            for (k = 0ul; k < 8ul; ++k) {
                /* t6 and t7, which texkill reads, mostly positive. */
                quad.t[i][k][c] = 2.0f * pick_float() +
                                  (k > 5ul ? 1.8f : 0.0f);
            }
        }
        with.fog_factor[i] = 0.5f + 0.5f * pick_float();
        for (k = 0ul; random_30 && k < 8ul; ++k) {
            for (c = 0ul; c < 4ul; ++c) {
                quad.v[i][k + 2ul][c] = quad.t[i][k][c];
            }
        }
        quad.pos[i][0] = (float)(10ul + (i & 1ul));
        quad.pos[i][1] = (float)(20ul + (i >> 1));
    }
    quad.face = random_30 && pick(2ul) == 0ul ? -1.0f : 1.0f;
    with.unbound = unbound;
    random_unbound = unbound;
    with.fog = fog;
    for (c = 0ul; c < 3ul; ++c) {
        with.fog_rgb[c] = 0.5f + 0.5f * pick_float();
    }
    with.texel = random_texel;
    with.tolerance = 2.0e-3f;

    random_wild = 0;
    if (v9x_sm_run(&program, &constants, &quad, random_interpreter_sample, 0,
                   &result) != V9X_SM_OK) {
        printf("FAIL ts_ps20 %s: the interpreter does not run it\n", name);
        ++failures;
        return 1;
    }
    for (i = 0ul; i < V9X_SM_LANES; ++i) {
        for (c = 0ul; c < 4ul; ++c) {
            if (!finite(result.oc[i][0][c]) ||
                fabs((double)result.oc[i][0][c]) > WILD) {
                random_wild = 1;
            }
        }
    }
    if (random_wild) {
        return 0;
    }
    failures += v9x_ts_check_ps20(name, &program, &constants, &quad, &result,
                                  &with);
    failures += v9x_ga102_check_ps20(name, &program, &constants, &quad,
                                     &result, &with);
    failures += v9x_gf108_check_ps20(name, &program, &constants, &quad,
                                     &result, &with);
    failures += v9x_gf108_tight_check_ps20(name, &program, &constants,
                                     &quad, &result, &with);
    return 1;
}

#define RANDOM_PROGRAMS 1500ul

static void random_programs(void)
{
    char name[32];
    v9x_u32 compared = 0ul;
    v9x_u32 n;
    v9x_u32 i;

    seed = 20291229ul;
    for (n = 0ul; n < RANDOM_PROGRAMS && failures < 5u; ++n) {
        put_declarations();
        live = 1ul;
        put(OP(V9X_SM_OP_MOV, 2ul));
        put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
        put(SRC(V9X_SM_FILE_TEXTURE, pick(8ul), XYZW));
        for (i = 4ul + pick(20ul); i != 0ul; --i) {
            if (pick(5ul) == 0ul) {
                random_lookup();
            } else {
                random_instruction();
            }
        }
        put(OP(V9X_SM_OP_MOV, 2ul));
        put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
        put(pick_source(0));
        put(END);
        sprintf(name, "random %lu", (unsigned long)n);
        compared += (v9x_u32)hold(name, pick(3ul) == 0ul ? 1ul : 0ul,
                                  pick(4ul) == 0ul ? pick(0x7ffful) : 0ul);
    }
    /* Most must have been compared, or this showed nothing. About one in
     * eight is not: a texldp by a w near zero leaves the range compared. */
    CHECK(failures != 0u || compared > RANDOM_PROGRAMS * 8ul / 10ul);
}

/* ---- Random 1.1 to 1.4 programs --------------------------------------- */

#define MOD1X(m)   ((v9x_u32)(m) << 24)
#define SHIFT1X(s) ((v9x_u32)(s) << 24)
#define COISSUED   0x40000000ul
#define PHASE1X    0x0000fffdul

static v9x_u32 minor1x;         /* the program's: 1 to 4 */
static v9x_u32 live_t;          /* 1.1 to 1.3's t registers written */

/* An arithmetic source. With exact, a colour or a constant without a
 * modifier, whose value both sides hold bit for bit. */
static v9x_u32 source1x(int exact, int alpha)
{
    v9x_u32 swizzle = alpha ? 0xfful : pick(4ul) == 0ul ? 0xfful : XYZW;
    v9x_u32 modifier = exact ? 0ul : pick(minor1x == 4ul ? 9ul : 7ul);
    v9x_u32 temps = minor1x == 4ul ? 6ul : 2ul;
    v9x_u32 n;

    if (pick(2ul) == 0ul) {
        modifier = 0ul;
    }
    n = pick(exact ? 2ul : 4ul);
    if (n == 0ul) {
        return SRC(V9X_SM_FILE_CONST, pick(8ul), swizzle) | MOD1X(modifier);
    }
    if (n == 1ul) {
        return SRC(V9X_SM_FILE_INPUT, pick(2ul), swizzle) | MOD1X(modifier);
    }
    if (n == 2ul && live_t != 0ul) {
        n = pick(4ul);
        while ((live_t & (1ul << n)) == 0ul) {
            n = (n + 1ul) & 3ul;
        }
        return SRC(V9X_SM_FILE_TEXTURE, n, swizzle) | MOD1X(modifier);
    }
    if (live == 0ul) {
        return SRC(V9X_SM_FILE_INPUT, 0ul, swizzle) | MOD1X(modifier);
    }
    n = pick(temps);
    while ((live & (1ul << n)) == 0ul) {
        n = (n + 1ul) % temps;
    }
    return SRC(V9X_SM_FILE_TEMP, n, swizzle) | MOD1X(modifier);
}

/* One arithmetic instruction into R(dst)'s channels of mask. */
static void put1x(v9x_u32 dst, v9x_u32 mask, v9x_u32 flags)
{
    static const v9x_u8 ops[8] = {
        V9X_SM_OP_MOV, V9X_SM_OP_ADD, V9X_SM_OP_SUB, V9X_SM_OP_MUL,
        V9X_SM_OP_MAD, V9X_SM_OP_LRP, V9X_SM_OP_DP3, V9X_SM_OP_CND
    };
    static const v9x_u8 sources[8] = { 1u, 2u, 2u, 2u, 3u, 3u, 2u, 3u };
    static const v9x_u8 shifts[7] = { 0u, 1u, 2u, 15u, 3u, 13u, 14u };
    v9x_u32 op = pick(8ul);
    v9x_u32 s;

    /* 1.1 to 1.3's cnd is of r0's alpha alone; cmp is 1.2's on. */
    if (op == 7ul && minor1x != 4ul) {
        op = 4ul;
    }
    put(op == 4ul && minor1x >= 2ul && pick(3ul) == 0ul
            ? V9X_SM_OP_CMP | flags : ops[op] | flags);
    s = token[used - 1ul] & 0xfffful;
    put(DST(V9X_SM_FILE_TEMP, dst, mask) |
        SHIFT1X(shifts[pick(minor1x == 4ul ? 7ul : 4ul)]) |
        (pick(3ul) == 0ul ? SAT : 0ul));
    op = sources[op];
    put(source1x(s == V9X_SM_OP_CMP || s == V9X_SM_OP_CND, mask == 8ul));
    while (--op != 0ul) {
        put(source1x(0, mask == 8ul));
    }
}

/* A few of them, the first into r0 whole, some of them pairs. */
static void arithmetic1x(v9x_u32 count)
{
    v9x_u32 temps = minor1x == 4ul ? 6ul : 2ul;
    v9x_u32 dst;

    put1x(0ul, 15ul, 0ul);
    live |= 1ul;
    while (count-- != 0ul) {
        dst = pick(temps);
        if (pick(3ul) == 0ul) {
            /* The alpha half may write another register. */
            put1x(dst, 7ul, 0ul);
            if ((live & (1ul << dst)) != 0ul) {
                put1x((live & 2ul) != 0ul ? pick(2ul) : dst, 8ul, COISSUED);
            }
        } else {
            put1x(dst, 15ul, 0ul);
            live |= 1ul << dst;
        }
    }
}

static v9x_u32 texture_reg(v9x_u32 n)
{
    return DST(V9X_SM_FILE_TEXTURE, n, 15ul);
}

/* A texture source of 1.1 to 1.3: t0, plain or _bx2. */
static v9x_u32 t0_source(void)
{
    return SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW) |
           MOD1X(pick(2ul) == 0ul ? 4ul : 0ul);
}

/* The texture half of a 1.1 to 1.3 program: t0, then forms that read it.
 * texreg2rgb, texdp3, texdp3tex and texm3x3 are 1.2's on, texm3x2depth
 * 1.3's. */
static void textures11(void)
{
    static const v9x_u8 forms[9] = {
        V9X_SM_OP_TEX, V9X_SM_OP_TEXCOORD, V9X_SM_OP_TEXBEM,
        V9X_SM_OP_TEXBEML, V9X_SM_OP_TEXREG2AR, V9X_SM_OP_TEXREG2GB,
        V9X_SM_OP_TEXREG2RGB, V9X_SM_OP_TEXDP3, V9X_SM_OP_TEXDP3TEX
    };
    static const v9x_u8 threes[4] = {
        V9X_SM_OP_TEXM3X3TEX, V9X_SM_OP_TEXM3X3SPEC,
        V9X_SM_OP_TEXM3X3VSPEC, V9X_SM_OP_TEXM3X3
    };
    v9x_u32 n;
    v9x_u32 op;

    put(pick(2ul) == 0ul ? V9X_SM_OP_TEX : V9X_SM_OP_TEXCOORD);
    put(texture_reg(0ul));
    live_t = 1ul;
    switch (pick(3ul)) {
    case 0ul:
        op = threes[pick(minor1x >= 2ul ? 4ul : 3ul)];
        put(V9X_SM_OP_TEXM3X3PAD); put(texture_reg(1ul)); put(t0_source());
        put(V9X_SM_OP_TEXM3X3PAD); put(texture_reg(2ul)); put(t0_source());
        put(op); put(texture_reg(3ul)); put(t0_source());
        if (op == V9X_SM_OP_TEXM3X3SPEC) {
            put(SRC(V9X_SM_FILE_CONST, pick(8ul), XYZW));
        }
        hold_stages.cube |= 8ul;
        live_t |= 8ul;
        return;
    case 1ul:
        op = minor1x == 3ul && pick(2ul) == 0ul ? V9X_SM_OP_TEXM3X2DEPTH
                                                : V9X_SM_OP_TEXM3X2TEX;
        put(V9X_SM_OP_TEXM3X2PAD); put(texture_reg(1ul)); put(t0_source());
        put(op); put(texture_reg(2ul)); put(t0_source());
        live_t |= op == V9X_SM_OP_TEXM3X2TEX ? 4ul : 0ul;
        break;
    default:
        for (n = 1ul; n < 3ul; ++n) {
            op = forms[pick(minor1x >= 2ul ? 9ul : 6ul)];
            put(op);
            put(texture_reg(n));
            if (op != V9X_SM_OP_TEX && op != V9X_SM_OP_TEXCOORD) {
                put(t0_source());
            }
            live_t |= 1ul << n;
        }
        break;
    }
    if (pick(3ul) == 0ul) {
        put(V9X_SM_OP_TEXKILL);
        put(texture_reg(3ul));
    } else {
        put(V9X_SM_OP_TEX);
        put(texture_reg(3ul));
        live_t |= 8ul;
        hold_stages.cube |= pick(2ul) << 3;
    }
}

/* 1.4: lookups and coordinates, arithmetic, and half the time a phase with
 * lookups of what that made. */
static void textures14(void)
{
    v9x_u32 n;

    for (n = 0ul; n < 6ul; ++n) {
        switch (pick(4ul)) {
        case 0ul:
            put(V9X_SM_OP_TEX);
            put(DST(V9X_SM_FILE_TEMP, n, 15ul));
            put(SRC(V9X_SM_FILE_TEXTURE, pick(6ul), XYZW));
            live |= 1ul << n;
            break;
        case 1ul:
            put(V9X_SM_OP_TEXCOORD);
            put(DST(V9X_SM_FILE_TEMP, n, 7ul));
            put(SRC(V9X_SM_FILE_TEXTURE, pick(6ul), XYZW));
            live |= 1ul << n;
            break;
        case 2ul:
            put(V9X_SM_OP_TEX);
            put(DST(V9X_SM_FILE_TEMP, n, 15ul));
            put(SRC(V9X_SM_FILE_TEXTURE, pick(6ul), 0xf4ul) | MOD1X(10ul));
            live |= 1ul << n;
            break;
        default:
            break;
        }
    }
    if (pick(2ul) == 0ul) {
        return;
    }
    arithmetic1x(pick(3ul));
    if (pick(2ul) == 0ul) {
        put(V9X_SM_OP_BEM);
        put(DST(V9X_SM_FILE_TEMP, 4ul, 3ul));
        put(source1x(0, 0));
        put(source1x(0, 0));
        live |= 1ul << 4;
    }
    put(PHASE1X);
    put(V9X_SM_OP_TEX);
    put(DST(V9X_SM_FILE_TEMP, 3ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW) |
        MOD1X(pick(3ul) == 0ul ? 9ul : 0ul));
    live |= 1ul << 3;
    if ((live & 0x10ul) != 0ul) {
        put(V9X_SM_OP_TEX);
        put(DST(V9X_SM_FILE_TEMP, 4ul, 15ul));
        put(SRC(V9X_SM_FILE_TEMP, 4ul, XYZW));
    }
    if (pick(3ul) == 0ul) {
        put(V9X_SM_OP_TEXKILL);
        put(DST(V9X_SM_FILE_TEXTURE, 5ul, 15ul));
    }
    if (pick(4ul) == 0ul && (live & 0x20ul) != 0ul) {
        put(V9X_SM_OP_TEXDEPTH);
        put(DST(V9X_SM_FILE_TEMP, 5ul, 15ul));
        live &= ~0x20ul;
    }
}

#define RANDOM_1X 2000ul

static void random_1x(void)
{
    char name[40];
    v9x_u32 compared = 0ul;
    v9x_u32 n;
    v9x_u32 i;
    v9x_u32 k;

    seed = 140229ul;
    for (n = 0ul; n < RANDOM_1X && failures < 5u; ++n) {
        memset(&hold_stages, 0, sizeof(hold_stages));
        for (i = 0ul; i < 8ul; ++i) {
            for (k = 0ul; k < 4ul; ++k) {
                hold_stages.bump[i][k] = pick_float();
            }
            hold_stages.luminance[i][0] = pick_float();
            hold_stages.luminance[i][1] = pick_float();
        }
        hold_max = pick(2ul) == 0ul ? 8.0f : 1.0f;
        minor1x = 1ul + pick(4ul);
        live = 0ul;
        live_t = 0ul;
        used = 0ul;
        put(0xffff0100ul | minor1x);
        if (minor1x == 4ul) {
            hold_stages.cube = pick(64ul) & pick(64ul);
            textures14();
        } else {
            hold_stages.projected = pick(16ul) & pick(16ul);
            textures11();
        }
        arithmetic1x(1ul + pick(6ul));
        put(END);
        sprintf(name, "random %lu, ps_1_%lu", (unsigned long)n,
                (unsigned long)minor1x);
        compared += (v9x_u32)hold(name, pick(3ul) == 0ul ? 1ul : 0ul,
                                  pick(4ul) == 0ul ? pick(64ul) : 0ul);
    }
    memset(&hold_stages, 0, sizeof(hold_stages));
    /* A projection, _dw or _dz by a value near zero leaves the range
     * compared. */
    printf("INFO ts_ps20: %lu of %lu random 1.x programs compared\n",
           (unsigned long)compared, (unsigned long)n);
    CHECK(failures != 0u || compared > RANDOM_1X * 7ul / 10ul);
}

/* ---- Random 3.0 programs ---------------------------------------------- */

#define PREDICATED30 0x10000000ul
#define REL30        0x00002000ul
#define P0(swz)      SRC(V9X_SM_FILE_PREDICATE, 0ul, swz)
#define AL           SRC(V9X_SM_FILE_LOOP, 0ul, XYZW)

static v9x_u32 loops30;     /* loops open where the next instruction goes */
static v9x_u32 with_al30;   /* and of those the ones with an aL */
static int in_call30;

/* Now and then the instruction whose op token is at op, its destination just
 * put, is made to depend on p0. */
static void predicate(v9x_u32 op)
{
    if (!random_30 || pick(4ul) != 0ul) {
        return;
    }
    token[op] = (token[op] | PREDICATED30) + (1ul << 24);
    put(P0(pick(2ul) == 0ul ? XYZW : pick(4ul) * 0x55ul) |
        (pick(3ul) == 0ul ? 13ul << 24 : 0ul));
}

static v9x_u32 comparison30(v9x_u32 op, v9x_u32 length)
{
    return OP(op, length) | ((1ul + pick(6ul)) << 16);
}

static void block30(v9x_u32 depth, v9x_u32 count);

/* One statement. What a branch turns on is exact, as frc's and cmp's sources
 * are: both sides must turn the same way. */
static void statement30(v9x_u32 depth)
{
    v9x_u32 dst = pick(RANDOM_TEMPS);
    v9x_u32 kind = pick(depth < 3ul ? 14ul : 9ul);
    int with_al;

    switch (kind) {
    case 5ul:
        random_lookup();
        return;
    case 6ul:
        put(comparison30(V9X_SM_OP_SETP, 3ul));
        put(DST(V9X_SM_FILE_PREDICATE, 0ul, 1ul + pick(15ul)));
        put(pick_source(1));
        put(pick_source(1));
        return;
    case 7ul:
        put(OP(pick(2ul) == 0ul ? V9X_SM_OP_DSX : V9X_SM_OP_DSY, 2ul));
        put(DST(V9X_SM_FILE_TEMP, dst, 1ul + pick(15ul)));
        /* An input or a constant, as Direct3D allows in a branch. */
        put((pick_source(1) & ~0x0f000000ul) |
            (pick(2ul) == 0ul ? NEGATE : 0ul));
        return;
    case 8ul:
        if (with_al30 != 0ul) {
            /* v2[aL] to v4[aL], aL at most 4 here. */
            put(OP(V9X_SM_OP_ADD, 4ul));
            put(DST(V9X_SM_FILE_TEMP, dst, 15ul) | SAT);
            put(SRC(V9X_SM_FILE_INPUT, 2ul + pick(3ul), pick(256ul)) | REL30);
            put(AL);
            put(pick_source(0));
        } else {
            put(OP(V9X_SM_OP_TEXLDD, 5ul));
            put(DST(V9X_SM_FILE_TEMP, dst, 15ul));
            put(pick_source(0) & ~0x0f000000ul);
            put(SRC(V9X_SM_FILE_SAMPLER, pick(8ul), XYZW));
            put(pick_source(1));
            put(pick_source(1));
        }
        return;
    case 9ul:
    case 10ul:
        put(comparison30(V9X_SM_OP_IFC, 2ul));
        put(pick_source(1));
        put(pick_source(1));
        break;
    case 11ul:
        put(OP(V9X_SM_OP_IF, 1ul));
        put(pick(2ul) == 0ul ? SRC(V9X_SM_FILE_CONSTBOOL, pick(16ul), XYZW)
                             : P0(pick(4ul) * 0x55ul) |
                                   (pick(2ul) == 0ul ? 13ul << 24 : 0ul));
        break;
    case 12ul:
    case 13ul:
        if (loops30 == 2ul) {
            random_instruction();
            return;
        }
        with_al = pick(2ul) == 0ul;
        if (with_al) {
            put(OP(V9X_SM_OP_LOOP, 2ul));
            put(AL);
        } else {
            put(OP(V9X_SM_OP_REP, 1ul));
        }
        put(SRC(V9X_SM_FILE_CONSTINT, pick(16ul), XYZW));
        ++loops30;
        with_al30 += with_al ? 1ul : 0ul;
        block30(depth + 1ul, 1ul + pick(3ul));
        if (pick(2ul) == 0ul) {
            if (pick(2ul) == 0ul) {
                put(comparison30(V9X_SM_OP_BREAKC, 2ul));
                put(pick_source(1));
                put(pick_source(1));
            } else {
                put(OP(V9X_SM_OP_BREAKP, 1ul));
                put(P0(pick(4ul) * 0x55ul));
            }
            block30(depth + 1ul, pick(3ul));
        }
        --loops30;
        with_al30 -= with_al ? 1ul : 0ul;
        put(OP(with_al ? V9X_SM_OP_ENDLOOP : V9X_SM_OP_ENDREP, 0ul));
        return;
    default:
        random_instruction();
        return;
    }

    /* An if: its two halves, and in a loop a break in the first. */
    block30(depth + 1ul, 1ul + pick(3ul));
    if (loops30 != 0ul && pick(3ul) == 0ul) {
        put(OP(V9X_SM_OP_BREAK, 0ul));
    }
    if (pick(2ul) == 0ul) {
        put(OP(V9X_SM_OP_ELSE, 0ul));
        block30(depth + 1ul, 1ul + pick(3ul));
    }
    put(OP(V9X_SM_OP_ENDIF, 0ul));
}

static void block30(v9x_u32 depth, v9x_u32 count)
{
    while (count-- != 0ul) {
        statement30(depth);
        if (!in_call30 && pick(12ul) == 0ul) {
            /* The subroutine, which every program ends with. */
            if (pick(2ul) == 0ul) {
                put(OP(V9X_SM_OP_CALL, 1ul));
                put(SRC(V9X_SM_FILE_LABEL, 0ul, XYZW));
            } else {
                put(OP(V9X_SM_OP_CALLNZ, 2ul));
                put(SRC(V9X_SM_FILE_LABEL, 0ul, XYZW));
                put(SRC(V9X_SM_FILE_CONSTBOOL, pick(16ul), XYZW));
            }
        }
    }
}

#define RANDOM_30 1500ul

static void random_3_0(void)
{
    char name[32];
    v9x_u32 compared = 0ul;
    v9x_u32 n;
    v9x_u32 i;

    seed = 300229ul;
    random_30 = 1;
    for (n = 0ul; n < RANDOM_30 && failures < 5u; ++n) {
        used = 0ul;
        put(0xffff0300ul);
        for (i = 0ul; i < 10ul; ++i) {
            put(OP(V9X_SM_OP_DCL, 2ul));
            put(0x80000000ul | (i < 2ul ? 10ul | (i << 16)
                                        : 5ul | ((i - 2ul) << 16)));
            put(DST(V9X_SM_FILE_INPUT, i, 15ul));
        }
        for (i = 0ul; i < 16ul; ++i) {
            put(OP(V9X_SM_OP_DCL, 2ul));
            put(0x80000000ul | (sampler_kind(i) << 27));
            put(DST(V9X_SM_FILE_SAMPLER, i, 15ul));
        }
        /* Every register is defined: one not written yet is zero. */
        live = (1ul << RANDOM_TEMPS) - 1ul;
        loops30 = 0ul;
        with_al30 = 0ul;
        in_call30 = 0;
        block30(0ul, 3ul + pick(6ul));
        put(OP(V9X_SM_OP_MOV, 2ul));
        put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
        put(pick_source(0));
        put(OP(V9X_SM_OP_RET, 0ul));
        put(OP(V9X_SM_OP_LABEL, 1ul));
        put(SRC(V9X_SM_FILE_LABEL, 0ul, XYZW));
        in_call30 = 1;
        block30(1ul, 1ul + pick(3ul));
        put(OP(V9X_SM_OP_RET, 0ul));
        put(END);
        if (used >= sizeof(token) / sizeof(token[0])) {
            continue;
        }
        sprintf(name, "random %lu, ps_3_0", (unsigned long)n);
        compared += (v9x_u32)hold(name, pick(4ul) == 0ul ? 1ul : 0ul,
                                  pick(4ul) == 0ul ? pick(0x7ffful) : 0ul);
    }
    random_30 = 0;
    printf("INFO ts_ps20: %lu of %lu random 3.0 programs compared\n",
           (unsigned long)compared, (unsigned long)n);
    /* A texldp by a value near zero, run more than once in a loop, leaves
     * the range compared. */
    CHECK(failures != 0u || compared > RANDOM_30 / 2ul);
}

/* What 3.0 has and the translator does not take. */
static void refusals30(void)
{
    static const v9x_u32 body[3][5] = {
        /* v0[aL] outside a loop; oC1; texldd on a cube. */
        { OP(V9X_SM_OP_MOV, 3ul), DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW) | REL30, AL, 0ul },
        { OP(V9X_SM_OP_MOV, 2ul), DST(V9X_SM_FILE_COLOROUT, 1ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW), 0ul, 0ul },
        { OP(V9X_SM_OP_TEXLDD, 5ul), DST(V9X_SM_FILE_TEMP, 0ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW), SRC(V9X_SM_FILE_SAMPLER, 0ul,
          XYZW), 0ul }
    };
    static const v9x_u32 length[3] = { 4ul, 3ul, 4ul };
    V9X_SM_PROGRAM program;
    struct v9x_ts_ps20_desc desc;
    v9x_u32 where;
    v9x_u32 n;
    v9x_u32 i;

    memset(&desc, 0, sizeof(desc));
    for (n = 0ul; n < 3ul; ++n) {
        used = 0ul;
        put(0xffff0300ul);
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000005ul);
        put(DST(V9X_SM_FILE_INPUT, 0ul, 15ul));
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x98000000ul);                      /* s0 a cube */
        put(DST(V9X_SM_FILE_SAMPLER, 0ul, 15ul));
        for (i = 0ul; i < length[n]; ++i) {
            put(body[n][i]);
        }
        if (n == 2ul) {
            put(SRC(V9X_SM_FILE_INPUT, 0ul, XYZW));
            put(SRC(V9X_SM_FILE_INPUT, 0ul, XYZW));
        }
        put(OP(V9X_SM_OP_MOV, 2ul));
        put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
        put(SRC(V9X_SM_FILE_INPUT, 0ul, XYZW));
        put(END);
        memset(&program, 0, sizeof(program));
        program.inst = parsed;
        program.room = (v9x_u32)(sizeof(parsed) / sizeof(parsed[0]));
        CHECK(v9x_sm_parse(token, used, &program, &where) == V9X_SM_OK);
        CHECK(v9x_ts_ps20_build(&program, &desc, &list) ==
              V9X_STATUS_UNSUPPORTED);
    }
}

/* 3.0's flags: the turns held to what Direct3D allows, aL's start and step
 * as they are, and booleans 1 or 0 in every channel. */
static void flags_table(void)
{
    static v9x_s32 ints[16][4];
    static v9x_u32 bools[16];
    static float constants[1][4];
    static v9x_u32 out[V9X_TS_PS30_TABLE_DWORDS];
    V9X_SM_PROGRAM program;
    const v9x_u32 *at;

    memset(&program, 0, sizeof(program));
    program.major = 3ul;
    program.pixel = 1ul;
    ints[0][0] = 300l;
    ints[0][1] = -5l;
    ints[0][2] = 7l;
    ints[15][0] = -1l;
    bools[1] = 0x80ul;
    v9x_ts_ps20_constants(&program, (const float (*)[4])constants, 1ul, 0,
                          (const v9x_s32 (*)[4])ints, bools,
                          V9X_TS_PS30_FOG, out);
    at = out + V9X_TS_PS30_INTS * 4ul;
    CHECK(at[0] == as_bits(255.0f) && at[1] == as_bits(-5.0f) &&
          at[2] == as_bits(7.0f) && at[60] == 0ul);
    at = out + V9X_TS_PS30_BOOLS * 4ul;
    CHECK(at[0] == 0ul && at[4] == as_bits(1.0f) && at[7] == as_bits(1.0f));
}

/* What neither the corpus nor the random programs ask. */
static void leftovers(void)
{
    flags_table();
    seed = 5ul;

    /* An empty sampler's alpha is one. */
    put_declarations();
    put(OP(V9X_SM_OP_TEX, 3ul));
    put(DST(V9X_SM_FILE_TEMP, 2ul, 15ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW));
    put(SRC(V9X_SM_FILE_SAMPLER, 5ul, XYZW));
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 2ul, XYZW));
    put(END);
    CHECK(hold("an empty sampler", 0ul, 1ul << 5) == 1);

    /* r3.zw and oC0.w are never written: zero. */
    put_declarations();
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_TEMP, 3ul, 3ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW));
    put(OP(V9X_SM_OP_ADD, 3ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 7ul));
    put(SRC(V9X_SM_FILE_TEMP, 3ul, XYZW));
    put(SRC(V9X_SM_FILE_CONST, 1ul, XYZW));
    put(END);
    CHECK(hold("registers part written", 0ul, 0ul) == 1);

    /* texkill of a register whose z was never written: zero, so no kill
     * by it. */
    put_declarations();
    put(OP(V9X_SM_OP_ABS, 2ul));
    put(DST(V9X_SM_FILE_TEMP, 3ul, 3ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW));
    put(OP(V9X_SM_OP_TEXKILL, 1ul));
    put(DST(V9X_SM_FILE_TEMP, 3ul, 15ul));
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 1ul, XYZW));
    put(END);
    CHECK(hold("texkill of a part written register", 0ul, 0ul) == 1);

    /* dp2add's third source is one channel, its first slot's. */
    put_declarations();
    put(OP(V9X_SM_OP_DP2ADD, 4ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW));
    put(SRC(V9X_SM_FILE_TEXTURE, 1ul, XYZW));
    put(SRC(V9X_SM_FILE_CONST, 4ul, 0x1bul));
    put(END);
    CHECK(hold("dp2add of c4.wzyx", 0ul, 0ul) == 1);
}

/*
 * ps_2_0's most: 32 lookups, each of the last one's result, and 64
 * arithmetic instructions, all but the last a mad of three constants, which
 * takes the most slots of any. It must fit the list.
 */
static void longest(void)
{
    v9x_u32 i;
    v9x_u32 n = 0ul;

    seed = 77ul;
    put_declarations();
    for (i = 0ul; i < 32ul; ++i) {
        put(OP(V9X_SM_OP_TEX, 3ul));
        put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
        put(i == 0ul ? SRC(V9X_SM_FILE_TEXTURE, 3ul, XYZW)
                     : SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
        put(SRC(V9X_SM_FILE_SAMPLER, i & 7ul, XYZW));
        for (; n < 2ul * (i + 1ul) && n < 63ul; ++n) {
            put(OP(V9X_SM_OP_MAD, 4ul));
            put(DST(V9X_SM_FILE_TEMP, 1ul + (n & 1ul), 15ul));
            put(SRC(V9X_SM_FILE_CONST, n & 31ul, XYZW));
            put(SRC(V9X_SM_FILE_CONST, (n + 9ul) & 31ul, XYZW));
            put(SRC(V9X_SM_FILE_CONST, (n + 20ul) & 31ul, XYZW));
        }
    }
    put(OP(V9X_SM_OP_MAD, 4ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(SRC(V9X_SM_FILE_TEMP, 1ul, XYZW));
    put(SRC(V9X_SM_FILE_TEMP, 2ul, XYZW));
    put(END);
    CHECK(hold("the longest ps_2_0", 1ul, 0ul) == 1);
    CHECK(list.slot_count == 63ul * 12ul + 4ul + 10ul);
    CHECK(list.fetch_count == 32ul);
}

/* ---- Limits ----------------------------------------------------------- */

/* One dword too few is refused, and the words past the room not written; a
 * null argument is refused. */
static void limits(void)
{
    V9X_SM_PROGRAM program;
    struct v9x_ts_ps20_desc desc;
    v9x_u32 needed = 0ul;
    v9x_u32 words = 0ul;
    v9x_u32 where;

    used = 0ul;
    put(PS_2_0);
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_CONST, 31ul, XYZW));
    put(END);
    memset(&program, 0, sizeof(program));
    program.inst = parsed;
    program.room = (v9x_u32)(sizeof(parsed) / sizeof(parsed[0]));
    CHECK(v9x_sm_parse(token, used, &program, &where) == V9X_SM_OK);
    memset(&desc, 0, sizeof(desc));
    CHECK(v9x_ts_ps20_build(&program, &desc, &list) == V9X_STATUS_OK);
    CHECK(list.input_count == 1ul && list.kills == 0ul);
    CHECK(v9x_eg_shader_from_ts(&list, code, PROGRAM_DWORDS, &needed) ==
          V9X_STATUS_OK);
    if (needed == 0ul) {
        return;
    }
    code[needed - 1ul] = 0xdeadbeeful;
    CHECK(v9x_eg_shader_from_ts(&list, code, needed - 1ul, &words) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(code[needed - 1ul] == 0xdeadbeeful);

    CHECK(v9x_ts_ps20_build(0, &desc, &list) == V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ts_ps20_build(&program, 0, &list) ==
          V9X_STATUS_INVALID_ARGUMENT);
    program.minor = 1ul;        /* ps_2_x */
    CHECK(v9x_ts_ps20_build(&program, &desc, &list) ==
          V9X_STATUS_UNSUPPORTED);
}

/* The vertex shader these draw with (d3d_eg.c): the core's 48-float vertex
 * out as the position and eleven parameters, each float in its place; and it
 * is the last of the window's slots, its words short of what follows. */
static void vertex_shader(void)
{
    static const v9x_u32 ends[3][2] = {
        { V9X_EG_WINDOW_SHADERS +
              V9X_EG_SLOT_VS_WIDE9 * V9X_EG_WINDOW_SHADER_BYTES,
          V9X_EG_WINDOW_PROGRAMS },
        { V9X_EG_WINDOW_PROGRAMS +
              V9X_EG_WINDOW_PROGRAM_COUNT * V9X_EG_WINDOW_PROGRAM_BYTES,
          V9X_EG_WINDOW_PROGRAMS9 },
        { V9X_EG_WINDOW_PROGRAMS9 + V9X_EG_WINDOW_PROGRAMS9_BYTES,
          V9X_EG_WINDOW_VERTICES }
    };
    float vertex[V9X_EG_WIDE9_STRIDE / 4ul];
    v9x_u32 words = v9x_eg_shader_wide9_vs(code);
    v9x_u32 n;
    v9x_u32 c;

    for (n = 0ul; n < V9X_EG_WIDE9_STRIDE / 4ul; ++n) {
        vertex[n] = 1.0f + 0.25f * (float)n;
    }
    v9x_ts_sim_reset(&sim, V9X_TS_SIM_VERTEX, V9X_EG_WIDE9_VS_GPRS);
    sim.vertex = (const v9x_u8 *)vertex;
    sim.vertex_bytes = V9X_EG_WIDE9_STRIDE;
    if (!v9x_ts_sim_run(&sim, code, words)) {
        printf("FAIL ts_ps20 wide9 VS: stopped at %lu (%s)\n",
               (unsigned long)sim.error_at, sim.error);
        ++failures;
        return;
    }
    CHECK(sim.params_exported == (1ul << V9X_EG_WIDE9_PARAMS) - 1ul);
    for (c = 0ul; c < 4ul; ++c) {
        CHECK(sim.pos[c] == vertex[c]);
        for (n = 0ul; n < V9X_EG_WIDE9_PARAMS; ++n) {
            CHECK(sim.param[n][c] == vertex[4ul + 4ul * n + c]);
        }
    }
    /* The window's pieces, each ending where the next begins or before. */
    for (n = 0ul; n < 3ul; ++n) {
        CHECK(ends[n][0] + (n == 0ul ? words * 4ul : 0ul) <= ends[n][1]);
    }
}

/* The value a stream leaves in context register at, by its last write. */
static v9x_u32 context_register(const struct v9x_eg_pm4 *stream, v9x_u32 at)
{
    v9x_u32 value = 0xfffffffful;
    v9x_u32 i = 0ul;
    v9x_u32 body;
    v9x_u32 first;

    while (i < stream->count) {
        body = ((stream->dwords[i] >> 16) & 0x3ffful) + 1ul;
        if (((stream->dwords[i] >> 8) & 0xfful) == V9X_EG_P3_SET_CONTEXT_REG) {
            first = V9X_EG_SET_CONTEXT_START + 4ul * stream->dwords[i + 1ul];
            if (at >= first && at < first + 4ul * (body - 1ul)) {
                value = stream->dwords[i + 2ul + (at - first) / 4ul];
            }
        }
        i += body + 1ul;
    }
    return value;
}

/* A pixel shader that exports depth: SQ_PGM_EXPORTS_PS a colour and Z, and
 * DB_SHADER_CONTROL Z_EXPORT_ENABLE, Z after the shader and no dual export
 * (evergreen_update_db_shader_control in Mesa's r600); with a kill, its bit
 * too. Without depth both as they were. */
static void depth_export(void)
{
    static v9x_u32 packets[512];
    static const v9x_u32 want[4][2] = {
        { 0x2ul, 0x210ul }, { 0x2ul, 0x240ul }, { 0x3ul, 0x01ul },
        { 0x3ul, 0x41ul }
    };
    struct v9x_eg_3d_state state;
    struct v9x_eg_pm4 stream;
    v9x_u32 n;

    memset(&state, 0, sizeof(state));
    state.target_gpu = 0x100ul;
    state.target_pitch = 64ul;
    state.target_height = 64ul;
    state.target_format = V9X_EG_COLOR_8_8_8_8;
    state.scissor_right = 64ul;
    state.scissor_bottom = 64ul;
    state.vs_gpu = 0x200ul;
    state.ps_gpu = 0x300ul;
    state.vs_gprs = 1ul;
    state.ps_gprs = 1ul;
    state.interpolants = 1ul;
    state.vertex_stride = 16ul;
    state.vertex_bytes = 48ul;
    for (n = 0ul; n < 4ul; ++n) {
        state.kill = n & 1ul;
        state.ps_depth = n >> 1;
        v9x_eg_pm4_begin(&stream, packets, 512ul);
        CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
        CHECK(context_register(&stream, 0x2884cul) == want[n][0]);
        CHECK(context_register(&stream, 0x2880cul) == want[n][1]);
    }
}

/* Runs after v9x_run_vi_ps20_tests, whose corpus it counts. */
unsigned int v9x_run_ts_ps20_tests(void)
{
    v9x_u32 named = programs;

    failures = 0u;
    /* test_vi_ps20.c's straight-line 2.0 shaders, two quads each. */
    CHECK(named >= 30ul);
    limits();
    vertex_shader();
    depth_export();
    leftovers();
    longest();
    random_programs();
    random_1x();
    random_3_0();
    refusals30();
    printf("INFO ts_ps20: %lu named runs and %lu random, %lu refused; at "
           "most %lu dwords, %lu registers, %lu slots, %lu clauses\n",
           (unsigned long)named, (unsigned long)(programs - named),
           (unsigned long)refused, (unsigned long)most_words,
           (unsigned long)most_gprs, (unsigned long)most_slots,
           (unsigned long)most_clauses);
    return failures;
}
