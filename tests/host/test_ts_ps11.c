/*
 * The TeraScale pixel shader 1.x translator (src\chipsets\ati\terascale\
 * ts_ps11.c) and the Evergreen words made from its list: each program run
 * in the shader core model (ts_sim.c) and held to the reference
 * interpreter (src\display32\d3d\d3d_ps11_ref.c), r0 within a tolerance and
 * the same pixels killed. Step 2 of docs\plans\ati-terascale-ps11.md.
 *
 * The named programs are test_vi_ps11.c's, which hands each one here as it
 * runs it, so both translators answer to the same cases. This file adds
 * random programs, the limits and the refusals. The corpus's alpha test
 * cases run here without the test: these chips do it in fixed function.
 *
 * What it cannot show is the hardware disagreeing with the model; step 3's
 * probe is for that.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ts_sim.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/ps11.h"
#include "velocity9x/ts_ps11.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define PROGRAM_DWORDS 2048ul
#define TOLERANCE      2.0e-4
/* A lookup this far out magnifies rounding past the tolerance: a
 * reflection off a normal of almost no length. Of no length at all it is
 * 0 / 0, which Direct3D leaves undefined. Such a pixel is not compared. */
#define WILD           20.0

static struct v9x_ts_program list;
static struct v9x_ts_sim sim;
static v9x_u32 code[PROGRAM_DWORDS];
static v9x_u32 table[V9X_TS_PS11_TABLE_DWORDS];

/* The largest of each, over every program. */
static v9x_u32 programs;
static v9x_u32 undefined;       /* pixels not compared */
static v9x_u32 most_words;
static v9x_u32 most_gprs;
static v9x_u32 most_slots;
static v9x_u32 most_clauses;

/* The run the sampler is called from. */
static const V9X_PS11_PROGRAM *sampled_program;
static const V9X_PS11_ENV *sampled_env;
static v9x_ps11_sample_fn sampled_with;
static const char *sampler_wrong;
static int wild;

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

static void interpreter_sample(void *user, v9x_u32 stage, v9x_u32 count,
                               const float *coords, float rgba[4])
{
    v9x_u32 n;

    for (n = 0ul; n < count; ++n) {
        if (!finite(coords[n]) || fabs((double)coords[n]) > WILD) {
            wild = 1;
        }
    }
    sampled_with(user, stage, count, coords, rgba);
}

/*
 * The model's sampler. What kind of texture the stage has comes from the
 * program and env, as the draw would bind it, and the coordinates must be
 * the ones that kind takes. A cube's (sc / |2 ma| + 1.5, tc / |2 ma| + 1.5,
 * face) goes back to the direction over its largest magnitude, which is
 * what the interpreter samples.
 */
static void sim_sample(void *user, v9x_u32 unit, v9x_u32 normalised,
                       const float coords[4], float rgba[4])
{
    v9x_u32 count = 2ul;
    v9x_u32 i;
    float d[3];
    float s;
    float t;

    if (unit > 3ul || (sampled_env->unbound & (1ul << unit)) != 0ul) {
        sampler_wrong = "a stage with no texture sampled";
        unit = 0ul;
    }
    if ((sampled_env->cube & (1ul << unit)) != 0ul) {
        s = (coords[0] - 1.5f) * 2.0f;
        t = (coords[1] - 1.5f) * 2.0f;
        switch ((long)floor((double)coords[2] + 0.5)) {
        case 0L: d[0] = 1.0f;  d[1] = -t;    d[2] = -s;    break;
        case 1L: d[0] = -1.0f; d[1] = -t;    d[2] = s;     break;
        case 2L: d[0] = s;     d[1] = 1.0f;  d[2] = t;     break;
        case 3L: d[0] = s;     d[1] = -1.0f; d[2] = -t;    break;
        case 4L: d[0] = s;     d[1] = -t;    d[2] = 1.0f;  break;
        case 5L: d[0] = -s;    d[1] = -t;    d[2] = -1.0f; break;
        default:
            sampler_wrong = "no such cube face";
            d[0] = d[1] = d[2] = 0.0f;
            break;
        }
        if (normalised != 0xful) {
            sampler_wrong = "a cube's coordinates not normalised";
        }
        sampled_with(user, unit, 3ul, d, rgba);
        return;
    }
    for (i = 0ul; i < sampled_program->count; ++i) {
        if (sampled_program->inst[i].dst_reg == unit &&
            sampled_program->inst[i].op >= V9X_PS11_TEXM3X3TEX) {
            count = 3ul;
        }
    }
    if ((normalised & ((1ul << count) - 1ul)) != (1ul << count) - 1ul) {
        sampler_wrong = "coordinates not normalised";
    }
    if (count == 2ul && coords[2] != 0.0f) {
        sampler_wrong = "a flat texture given a third coordinate";
    }
    sampled_with(user, unit, count, coords, rgba);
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

    for (s = 0ul; s < 3ul; ++s) {
        reg[s] = -1l;
    }
    for (c = 0ul; c < list.clause_count; ++c) {
        clause = &list.clause[c];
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
                }
            }
            if (slot->op == V9X_TS_OP_RECIP &&
                (group != 1ul || slot->last == 0u)) {
                return "a reciprocal not alone";
            }
            if (slot->op == V9X_TS_OP_KILLGT &&
                (c + 1ul != list.clause_count ||
                 i + 1ul != clause->count)) {
                return "a kill not last";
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

static unsigned int compare(const char *name, const V9X_PS11_PROGRAM *program,
                            const V9X_PS11_ENV *env, v9x_u32 pixels,
                            float (*attribute)(v9x_u32 p, v9x_u32 a,
                                               v9x_u32 c),
                            v9x_ps11_sample_fn sample, v9x_u32 fog,
                            const float fog_rgb[3])
{
    struct v9x_ts_ps11_desc desc;
    V9X_PS11_PIXEL pixel;
    const char *broken;
    v9x_status status;
    v9x_u32 words = 0ul;
    v9x_u32 p;
    v9x_u32 a;
    v9x_u32 c;
    float out[4];
    int kept;

    desc.cube = env->cube;
    desc.projected = env->projected;
    desc.unbound = env->unbound;
    desc.fog = fog;
    status = v9x_ts_ps11_build(program, &desc, &list);
    if (status != V9X_STATUS_OK) {
        printf("FAIL ts_ps11 %s: does not translate (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }
    broken = list_broken();
    if (broken != 0) {
        printf("FAIL ts_ps11 %s: %s\n", name, broken);
        return 1u;
    }
    status = v9x_eg_shader_from_ts(&list, code, PROGRAM_DWORDS, &words);
    if (status != V9X_STATUS_OK) {
        printf("FAIL ts_ps11 %s: does not encode (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }
    note_largest(words);
    if (list.kills != program->has_kill) {
        printf("FAIL ts_ps11 %s: kills %lu\n", name,
               (unsigned long)list.kills);
        return 1u;
    }

    /* The fog constant is the caller's; the one nobody uses is junk. */
    memset(table, 0xcc, sizeof(table));
    v9x_ts_ps11_constants(program, env, table);
    for (c = 0ul; c < 3ul && fog != 0ul; ++c) {
        table[V9X_TS_PS11_FOG * 4u + c] = as_bits(fog_rgb[c]);
    }
    sampled_program = program;
    sampled_env = env;
    sampled_with = sample;

    for (p = 0ul; p < pixels; ++p) {
        for (a = 0ul; a < V9X_TS_PS11_INPUTS; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                if (a < 2ul) {
                    pixel.v[a][c] = attribute(p, a, c);
                } else {
                    pixel.tc[a - 2ul][c] = attribute(p, a, c);
                }
            }
        }
        wild = 0;
        kept = v9x_ps11_run(program, env, &pixel, interpreter_sample, 0, out);
        for (c = 0ul; fog != 0ul && c < 4ul; ++c) {
            out[c] = out[c] < 0.0f ? 0.0f : out[c] > 1.0f ? 1.0f : out[c];
            if (c < 3ul) {
                out[c] = (out[c] - fog_rgb[c]) * pixel.v[1][3] + fog_rgb[c];
            }
        }

        v9x_ts_sim_reset(&sim, V9X_TS_SIM_PIXEL, list.gprs);
        sim.params_in = list.input_count;
        for (a = 0ul; a < list.input_count; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                sim.param_in[a][c] = attribute(p, list.input[a], c);
            }
        }
        sim.constants[0] = (const float *)table;
        sim.constant_count[0] = V9X_TS_PS11_CONSTANTS;
        sim.sample = sim_sample;
        sampler_wrong = 0;
        if (!v9x_ts_sim_run(&sim, code, words)) {
            printf("FAIL ts_ps11 %s: the model stopped at dword %lu of %lu "
                   "(%s)\n", name, (unsigned long)sim.error_at,
                   (unsigned long)words, sim.error);
            return 1u;
        }
        if (sampler_wrong != 0) {
            printf("FAIL ts_ps11 %s: pixel %lu: %s\n", name,
                   (unsigned long)p, sampler_wrong);
            return 1u;
        }
        if (kept != (sim.killed == 0ul)) {
            printf("FAIL ts_ps11 %s: pixel %lu %s by the interpreter only\n",
                   name, (unsigned long)p, kept ? "kept" : "killed");
            return 1u;
        }
        if (wild) {
            ++undefined;
            continue;
        }
        for (c = 0ul; kept && c < 4ul; ++c) {
            if (!finite(sim.colour[c]) ||
                fabs((double)(sim.colour[c] - out[c])) > TOLERANCE) {
                printf("FAIL ts_ps11 %s: pixel %lu channel %lu: program %f, "
                       "interpreter %f\n", name, (unsigned long)p,
                       (unsigned long)c, (double)sim.colour[c],
                       (double)out[c]);
                return 1u;
            }
        }
    }
    return 0u;
}

/* test_vi_ps11.c's check_case calls this for each of its programs. */
unsigned int v9x_ts_compare_ps11(const char *name, const v9x_u32 *tokens,
                                 v9x_u32 dwords, const V9X_PS11_ENV *env,
                                 v9x_u32 pixels,
                                 float (*attribute)(v9x_u32 p, v9x_u32 a,
                                                    v9x_u32 c),
                                 v9x_ps11_sample_fn sample, v9x_u32 fog,
                                 const float fog_rgb[3])
{
    V9X_PS11_PROGRAM program;
    v9x_u32 where;

    if (v9x_ps11_parse(tokens, dwords, &program, &where) != V9X_PS11_OK) {
        printf("FAIL ts_ps11 %s: does not parse\n", name);
        return 1u;
    }
    return compare(name, &program, env, pixels, attribute, sample, fog,
                   fog_rgb);
}

/* ---- Random programs ----------------------------------------------- */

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

static float random_attribute[8][V9X_TS_PS11_INPUTS][4];

static float random_input(v9x_u32 p, v9x_u32 a, v9x_u32 c)
{
    return random_attribute[p][a][c];
}

static void random_texel(void *user, v9x_u32 stage, v9x_u32 count,
                         const float *coords, float rgba[4])
{
    double s = 0.3 * (double)stage;
    v9x_u32 k;

    (void)user;
    for (k = 0ul; k < count; ++k) {
        s += (double)coords[k] * (0.31 + 0.17 * (double)k);
    }
    for (k = 0ul; k < 4ul; ++k) {
        rgba[k] = (float)(0.5 + 0.45 * sin(s + 0.7 * (double)k));
    }
}

static v9x_u32 token[160];
static v9x_u32 used;

#define DST(file, reg, mask, sat, shift) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | \
     (((v9x_u32)(shift) & 15ul) << 24) | ((v9x_u32)(sat) << 20) | \
     ((v9x_u32)(mask) << 16) | (v9x_u32)(reg))
#define SRC(file, reg, swizzle, mod) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(mod) << 24) | \
     ((v9x_u32)(swizzle) << 16) | (v9x_u32)(reg))
#define XYZW     0xe4ul
#define AAAA     0xfful
#define COISSUE  0x40000000ul
#define TEMP     V9X_PS11_FILE_TEMP
#define TEXTURE  V9X_PS11_FILE_TEXTURE

static void put(v9x_u32 word)
{
    token[used++] = word;
}

/* Texture instructions for stages 0 on; returns the stages that hold a
 * colour afterwards. */
static v9x_u32 random_textures(void)
{
    v9x_u32 stages = pick(5ul);
    v9x_u32 have = 0ul;
    v9x_u32 stage;
    v9x_u32 what;
    v9x_u32 mod;

    for (stage = 0ul; stage < stages; ++stage) {
        what = pick(8ul);
        mod = pick(2ul) != 0ul ? V9X_PS11_SRC_SIGN : V9X_PS11_SRC_NONE;
        if (stage == 1ul && stages == 4ul && have == 1ul && what < 4ul) {
            /* texm3x3pad twice, then tex, spec or vspec. */
            put(73ul); put(DST(TEXTURE, 1, 15, 0, 0));
            put(SRC(TEXTURE, 0, XYZW, mod));
            put(73ul); put(DST(TEXTURE, 2, 15, 0, 0));
            put(SRC(TEXTURE, 0, XYZW, mod));
            put(what == 0ul ? 74ul : what == 1ul ? 76ul : 77ul);
            put(DST(TEXTURE, 3, 15, 0, 0));
            put(SRC(TEXTURE, 0, XYZW, mod));
            if (what == 1ul) {
                put(SRC(V9X_PS11_FILE_CONST, pick(8ul), XYZW, 0));
            }
            return have | 8ul;
        }
        if (what < 4ul || have == 0ul) {
            put(what == 0ul ? 64ul : 66ul);         /* texcoord, tex */
            put(DST(TEXTURE, stage, 15, 0, 0));
            have |= 1ul << stage;
        } else if (what == 4ul) {
            put(65ul);                              /* texkill */
            put(DST(TEXTURE, stage, 15, 0, 0));
        } else {
            put(what == 5ul ? 68ul : 67ul);         /* texbeml, texbem */
            put(DST(TEXTURE, stage, 15, 0, 0));
            put(SRC(TEXTURE, 0, XYZW, mod));
            have |= 1ul << stage;
        }
    }
    return have;
}

static void random_source(v9x_u32 have)
{
    v9x_u32 file = pick(4ul);
    v9x_u32 reg;
    v9x_u32 mod = pick(2ul) != 0ul ? pick(7ul) : 0ul;

    if (file == V9X_PS11_FILE_TEXTURE) {
        /* Now and then one no texture instruction wrote: it reads 0. */
        reg = pick(4ul);
        if ((have & (1ul << reg)) == 0ul && pick(8ul) != 0ul) {
            file = V9X_PS11_FILE_CONST;
        }
    } else {
        reg = pick(file == V9X_PS11_FILE_CONST ? 8ul : 2ul);
    }
    put(SRC(file, reg, pick(4ul) == 0ul ? AAAA : XYZW, mod));
}

static void random_arithmetic(v9x_u32 have, v9x_u32 count)
{
    static const v9x_u8 opcode[8] = { 1, 2, 3, 5, 4, 18, 8, 80 };
    static const v9x_u8 sources[8] = { 1, 2, 2, 2, 3, 3, 2, 3 };
    static const v9x_u8 shift[4] = { 0, 1, 2, 15 };
    v9x_u32 mask;
    v9x_u32 pair = 0ul;
    v9x_u32 n;
    v9x_u32 i;
    v9x_u32 s;

    for (n = 0ul; n < count; ++n) {
        i = pick(8ul);
        mask = pick(3ul) == 0ul ? 7ul : pick(4ul) == 0ul ? 8ul : 15ul;
        if (pair != 0ul) {
            /* The other half of a co-issued pair, either way round; dp3 is
             * not for alpha. */
            mask = pair;
            i = i == 6ul && mask == 8ul ? 4ul : i;
        } else if (i == 6ul) {
            mask = 7ul;
        }
        put(opcode[i] | (pair != 0ul ? COISSUE : 0ul));
        put(DST(TEMP, n + 1ul == count ? 0ul : pick(2ul), mask,
                pick(3ul) == 0ul, shift[pick(4ul)]));
        for (s = 0ul; s < sources[i]; ++s) {
            if (i == 7ul && s == 0ul) {
                put(SRC(TEMP, 0, AAAA, 0));     /* cnd reads r0.a */
            } else {
                random_source(have);
            }
        }
        pair = pair != 0ul || mask == 15ul || pick(2ul) == 0ul ? 0ul
                                                               : 15ul - mask;
    }
}

#define RANDOM_PROGRAMS 4000ul
#define RANDOM_PIXELS   4ul

static void random_programs(void)
{
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    float fog_rgb[3];
    char name[40];
    v9x_u32 where;
    v9x_u32 ran = 0ul;
    v9x_u32 have;
    v9x_u32 n;
    v9x_u32 i;
    v9x_u32 a;
    v9x_u32 c;

    seed = 20261227ul;
    for (n = 0ul; n < RANDOM_PROGRAMS && failures < 5u; ++n) {
        used = 0ul;
        put(0xffff0101ul);
        have = random_textures();
        random_arithmetic(have, 1ul + pick(8ul));
        put(0x0000fffful);
        if (v9x_ps11_parse(token, used, &program, &where) != V9X_PS11_OK) {
            continue;       /* 1.1 does not allow it */
        }
        memset(&env, 0, sizeof(env));
        for (i = 0ul; i < 8ul; ++i) {
            for (c = 0ul; c < 4ul; ++c) {
                env.c[i][c] = pick_float() * 1.25f;
            }
        }
        for (i = 0ul; i < 4ul; ++i) {
            for (c = 0ul; c < 4ul; ++c) {
                env.bump[i][c] = pick_float() * 0.5f;
            }
            env.luminance[i][0] = pick_float();
            env.luminance[i][1] = pick_float();
        }
        env.projected = pick(16ul);
        env.unbound = pick(4ul) == 0ul ? pick(16ul) : 0ul;
        env.cube = pick(16ul);
        for (i = 0ul; i < program.count; ++i) {
            if (program.inst[i].op == V9X_PS11_TEXBEM ||
                program.inst[i].op == V9X_PS11_TEXBEML) {
                env.cube &= ~(1ul << program.inst[i].dst_reg);
            }
        }
        for (i = 0ul; i < RANDOM_PIXELS; ++i) {
            for (a = 0ul; a < V9X_TS_PS11_INPUTS; ++a) {
                for (c = 0ul; c < 4ul; ++c) {
                    random_attribute[i][a][c] = pick_float();
                }
                /* A w to divide by. */
                if (a >= 2ul) {
                    random_attribute[i][a][3] =
                        1.0f + 0.5f * random_attribute[i][a][3];
                }
            }
        }
        for (c = 0ul; c < 3ul; ++c) {
            fog_rgb[c] = 0.5f + 0.5f * pick_float();
        }
        sprintf(name, "random %lu", (unsigned long)n);
        failures += compare(name, &program, &env, RANDOM_PIXELS, random_input,
                            random_texel, pick(2ul), fog_rgb);
        ++ran;
    }
    /* A generator the parser mostly refuses would test little. */
    CHECK(failures != 0u || ran > RANDOM_PROGRAMS / 2ul);
}

/* ---- Limits, refusals and the table --------------------------------- */

/* The most a 1.1 program can ask for: four stages of a reflection's worth
 * of texture work, and eight lrps whose every source needs a step of its
 * own. */
static void largest_program(void)
{
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    static const float fog_rgb[3] = { 0.25f, 0.5f, 0.75f };
    v9x_u32 where;
    v9x_u32 i;
    v9x_u32 p;
    v9x_u32 a;
    v9x_u32 c;

    used = 0ul;
    put(0xffff0101ul);
    put(66ul); put(DST(TEXTURE, 0, 15, 0, 0));
    for (i = 1ul; i < 4ul; ++i) {
        put(68ul); put(DST(TEXTURE, i, 15, 0, 0));
        put(SRC(TEXTURE, 0, XYZW, V9X_PS11_SRC_SIGN));
    }
    for (i = 0ul; i < 8ul; ++i) {
        put(18ul);
        put(DST(TEMP, i & 1ul, 15, 0, 1));
        put(SRC(TEXTURE, i & 3ul, XYZW, V9X_PS11_SRC_SIGN));
        put(SRC(V9X_PS11_FILE_INPUT, i & 1ul, XYZW, V9X_PS11_SRC_BIASNEG));
        put(SRC(V9X_PS11_FILE_CONST, i, XYZW, V9X_PS11_SRC_COMP));
    }
    put(0x0000fffful);
    CHECK(v9x_ps11_parse(token, used, &program, &where) == V9X_PS11_OK);
    memset(&env, 0, sizeof(env));
    env.projected = 0xful;
    seed = 7ul;
    for (i = 0ul; i < 8ul; ++i) {
        for (c = 0ul; c < 4ul; ++c) {
            env.c[i][c] = pick_float();
        }
    }
    for (p = 0ul; p < RANDOM_PIXELS; ++p) {
        for (a = 0ul; a < V9X_TS_PS11_INPUTS; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                random_attribute[p][a][c] = 1.0f + 0.25f * pick_float();
            }
        }
    }
    failures += compare("the largest", &program, &env, RANDOM_PIXELS,
                        random_input, random_texel, 1ul, fog_rgb);
    /* It must need the second clause its length is a test of. */
    CHECK(list.slot_count > V9X_TS_CLAUSE_SLOTS);
}

static void refusals(void)
{
    V9X_PS11_PROGRAM program;
    struct v9x_ts_ps11_desc desc;
    v9x_u32 where;
    v9x_u32 words = 0ul;
    v9x_u32 needed = 0ul;

    memset(&desc, 0, sizeof(desc));
    used = 0ul;
    put(0xffff0101ul);
    put(66ul); put(DST(TEXTURE, 0, 15, 0, 0));
    put(67ul); put(DST(TEXTURE, 1, 15, 0, 0)); put(SRC(TEXTURE, 0, XYZW, 0));
    put(1ul); put(DST(TEMP, 0, 15, 0, 0)); put(SRC(TEXTURE, 1, XYZW, 0));
    put(0x0000fffful);
    CHECK(v9x_ps11_parse(token, used, &program, &where) == V9X_PS11_OK);
    desc.cube = 2ul;        /* texbem on a cube */
    CHECK(v9x_ts_ps11_build(&program, &desc, &list) ==
          V9X_STATUS_UNSUPPORTED);
    desc.cube = 0ul;
    CHECK(v9x_ts_ps11_build(&program, &desc, &list) == V9X_STATUS_OK);

    /* One dword too few, and the words past the room not written. */
    CHECK(v9x_eg_shader_from_ts(&list, code, PROGRAM_DWORDS, &needed) ==
          V9X_STATUS_OK);
    if (needed == 0ul) {
        return;
    }
    code[needed - 1ul] = 0xdeadbeeful;
    CHECK(v9x_eg_shader_from_ts(&list, code, needed - 1ul, &words) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(code[needed - 1ul] == 0xdeadbeeful);
    CHECK(v9x_eg_shader_from_ts(&list, code, needed, &words) ==
          V9X_STATUS_OK && words == needed);

    CHECK(v9x_ts_ps11_build(0, &desc, &list) == V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ts_ps11_build(&program, 0, &list) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_eg_shader_from_ts(&list, 0, 64ul, &words) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void constants(void)
{
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    v9x_u32 not_a_number;
    v9x_u32 where;

    used = 0ul;
    put(0xffff0101ul);
    put(81ul); put(DST(V9X_PS11_FILE_CONST, 3, 15, 0, 0));
    put(0x3f400000ul); put(0xbf000000ul); put(0x3e800000ul);
    put(0x3fc00000ul);                          /* 0.75 -0.5 0.25 1.5 */
    put(1ul); put(DST(TEMP, 0, 15, 0, 0));
    put(SRC(V9X_PS11_FILE_CONST, 3, XYZW, 0));
    put(0x0000fffful);
    CHECK(v9x_ps11_parse(token, used, &program, &where) == V9X_PS11_OK);

    memset(&env, 0, sizeof(env));
    env.c[0][0] = 0.25f;
    env.c[3][0] = -0.125f;                      /* the def wins */
    env.c[7][1] = 2.0f;                         /* clamped */
    not_a_number = 0x7fc00000ul;
    memcpy(&env.c[6][2], &not_a_number, sizeof(not_a_number));
    env.bump[2][3] = -0.75f;                    /* not clamped to 1.1's */
    env.luminance[3][1] = 0.5f;
    table[V9X_TS_PS11_FOG * 4u] = 0xfeedfaceul;
    v9x_ts_ps11_constants(&program, &env, table);
    CHECK(table[0] == as_bits(0.25f));
    CHECK(table[12] == 0x3f400000ul && table[13] == 0xbf000000ul);
    CHECK(table[15] == as_bits(1.0f));
    CHECK(table[29] == as_bits(1.0f));
    CHECK(table[26] == as_bits(-1.0f));
    CHECK(table[V9X_TS_PS11_BUMP * 4u + 11u] == as_bits(-0.75f));
    CHECK(table[V9X_TS_PS11_LUMINANCE * 4u + 7u] == as_bits(0.5f));
    CHECK(table[V9X_TS_PS11_FOG * 4u] == 0xfeedfaceul);
}

unsigned int v9x_run_ts_ps11_tests(void)
{
    failures = 0u;
    constants();
    refusals();
    largest_program();
    random_programs();
    /* Skipping is for a few odd pixels, not a way to pass. */
    CHECK(undefined < programs / 50ul);
    printf("INFO ts_ps11: %lu programs held to the interpreter (%lu "
           "undefined pixels skipped), at most %lu dwords, %lu slots, %lu "
           "clauses, %lu registers\n", (unsigned long)programs,
           (unsigned long)undefined, (unsigned long)most_words,
           (unsigned long)most_slots, (unsigned long)most_clauses,
           (unsigned long)most_gprs);
    return failures;
}
