/*
 * The GA102 vertex programs (velocity9x\ga102_vs.h, src\chipsets\nvidia\
 * ga102\ga102_ps20.c), each run in a host model of the instructions the
 * encoder emits (ga102_sh_sim.c) and held to the vertex reference
 * (d3d_shader9_vs_ref.c), to the chip's scheduling rules and to its header.
 *
 * The programs are test_vi_vs.c's and test_ts_vs.c's, the random ones
 * included: test_ts_vs.c hands each here as it runs it. This file adds what
 * is this translator's own.
 *
 * What the model cannot show is the hardware disagreeing with Mesa, or how
 * its vertex fetch reads the seventeen element types.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ga102_sh_sim.h"
#include "ga102_vs_check.h"
#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_vs.h"
#include "../../src/display32/d3d/d3d_vs11_sm.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* d3d_ga102.c's V9X_D3D_GA102_WORDS_MAX. */
#define PROGRAM_WORDS 32768ul
#define JUNK          0xccccccccul
#define POSITION      (V9X_GA102_ATTR_POSITION / 4ul)
#define ONE           0x3f800000ul

static v9x_u32 program_words[PROGRAM_WORDS];
static v9x_u32 table[V9X_GA102_VS_TABLE_WORDS];
static struct ga102_sim sim;

static v9x_u32 programs;
static v9x_u32 most_words;
static v9x_u32 most_registers;

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float as_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static int near_to(float got, float want, float tolerance)
{
    double scale = fabs((double)want) > 1.0 ? fabs((double)want) : 1.0;

    if (as_bits(got) == as_bits(want)) {
        return 1;
    }
    /* Asked of the bits: Open Watcom's `x < limit` is true for a NaN. */
    return (as_bits(got) & 0x7f800000ul) != 0x7f800000ul &&
           (as_bits(want) & 0x7f800000ul) != 0x7f800000ul &&
           fabs((double)got - (double)want) <= (double)tolerance * scale;
}

/* The words at an attribute address, written, against want. */
static unsigned int compare(const char *name, const char *what, v9x_u32 at,
                            const float *want, v9x_u32 count,
                            float tolerance)
{
    v9x_u32 c;

    for (c = 0ul; c < count; ++c) {
        if (sim.out_written[at + c] == 0ul ||
            !near_to(as_float(sim.out[at + c]), want[c], tolerance)) {
            printf("FAIL ga102_vs %s: %s.%lu %g, reference %g\n", name, what,
                   (unsigned long)c, (double)as_float(sim.out[at + c]),
                   (double)want[c]);
            return 1u;
        }
    }
    return 0u;
}

/* The header names each attribute the program reads and writes, and no
 * other. */
static const char *header_wrong(void)
{
    v9x_u32 named;
    v9x_u32 at;

    for (at = 0ul; at < 0x280ul / 4ul; ++at) {
        named = (program_words[5ul + at / 32ul] >> (at % 32ul)) & 1ul;
        if (named != sim.in_read[at]) {
            return "the header names other inputs";
        }
    }
    for (at = 0x40ul / 4ul; at < 0x280ul / 4ul; ++at) {
        named = (program_words[13ul + (at - 16ul) / 32ul] >>
                 ((at - 16ul) % 32ul)) & 1ul;
        if (named != sim.out_written[at]) {
            return "the header names other outputs";
        }
    }
    for (at = V9X_GA102_VS_ATTR_DISTANCE / 4ul;
         at < V9X_GA102_VS_ATTR_DISTANCE / 4ul + 8ul; ++at) {
        named = (program_words[13ul + (at - 16ul) / 32ul] >>
                 ((at - 16ul) % 32ul)) & 1ul;
        if (named != sim.out_written[at]) {
            return "the header names other clip distances";
        }
    }
    return 0;
}

/* Planes the distances to which tell each component and each plane apart. */
static const float clip_planes[V9X_GA102_VS_PLANES][4] = {
    { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, -1.0f, 0.0f, 0.5f },
    { 0.0f, 0.0f, 2.0f, -1.0f }, { 0.5f, 0.25f, -0.75f, 1.0f },
    { 0.0f, 0.0f, 0.0f, 1.0f }, { -1.0f, 2.0f, 0.125f, -0.5f }
};

static void put_planes(const struct v9x_ga102_vs_info *info, v9x_u32 planes)
{
    v9x_u32 n;

    for (n = 0ul; n < planes * 4ul; ++n) {
        table[info->planes * 4ul + n] = as_bits(clip_planes[n / 4ul][n % 4ul]);
    }
}

/* The distances of a program built for `planes`, from its own position; a
 * point's from its centre, which `centre` is. */
static int distances_wrong(const char *name, const float *centre,
                           v9x_u32 planes, float tolerance)
{
    float want;
    v9x_u32 n;
    v9x_u32 at;

    for (n = 0ul; n < 8ul; ++n) {
        at = V9X_GA102_VS_ATTR_DISTANCE / 4ul + n;
        if (sim.out_written[at] != (n < planes ? 1u : 0u)) {
            printf("FAIL ga102_vs %s: distance %lu of %lu\n", name,
                   (unsigned long)n, (unsigned long)planes);
            return 1;
        }
        if (n >= planes) {
            continue;
        }
        want = centre[0] * clip_planes[n][0] + centre[1] * clip_planes[n][1] +
               centre[2] * clip_planes[n][2] + centre[3] * clip_planes[n][3];
        if (!near_to(as_float(sim.out[at]), want, tolerance)) {
            printf("FAIL ga102_vs %s: plane %lu is %g, not %g\n", name,
                   (unsigned long)n, (double)as_float(sim.out[at]),
                   (double)want);
            return 1;
        }
    }
    return 0;
}

/* The program built, scheduled right, and run; sim's inputs already set. */
static int run_built(const char *name,
                     const struct v9x_ga102_program *built,
                     const struct v9x_ga102_vs_info *info)
{
    v9x_u32 hazard;
    const char *wrong;

    ++programs;
    most_words = built->words > most_words ? built->words : most_words;
    most_registers = built->registers > most_registers ? built->registers
                                                       : most_registers;
    hazard = ga102_sh_hazard(program_words + V9X_GA102_SPH_WORDS,
                             built->words - V9X_GA102_SPH_WORDS);
    if (hazard != 0ul) {
        printf("FAIL ga102_vs %s: instruction %lu runs too early\n", name,
               (unsigned long)(hazard - 1ul));
        return 0;
    }
    memset(sim.reg, 0xcc, sizeof(sim.reg));
    memset(sim.pred, 0x55, sizeof(sim.pred));
    memset(sim.in_read, 0, sizeof(sim.in_read));
    memset(sim.out_written, 0, sizeof(sim.out_written));
    memset(sim.c, 0xcc, sizeof(sim.c));
    memcpy(sim.c, table, info->rows * 16ul);
    sim.c_words = info->rows * 4ul;
    if (!ga102_sim_run(&sim, program_words + V9X_GA102_SPH_WORDS,
                       built->words - V9X_GA102_SPH_WORDS, 0)) {
        printf("FAIL ga102_vs %s: the model stopped at instruction %lu "
               "(%s)\n", name, (unsigned long)sim.error_at, sim.error);
        return 0;
    }
    wrong = header_wrong();
    if (wrong != 0) {
        printf("FAIL ga102_vs %s: %s\n", name, wrong);
        return 0;
    }
    return 1;
}

unsigned int v9x_ga102_check_vs(const char *name,
                                const V9X_SM_PROGRAM *program,
                                const float (*c)[4], v9x_u32 c_count,
                                const V9X_SM_VS_INPUT *input,
                                const V9X_SM_VS_OUTPUT *want,
                                const struct v9x_ts_vs_case *with,
                                float tolerance)
{
    struct v9x_ga102_vs_desc desc;
    struct v9x_ga102_vs_info info;
    struct v9x_ga102_program built;
    v9x_u32 figures[V9X_GA102_VS_FIGURE_WORDS];
    v9x_status status;
    v9x_u32 at;
    v9x_u32 n;
    v9x_u32 k;

    memset(&desc, 0, sizeof(desc));
    desc.defaulted = with->defaulted;
    /* What a type without a w gives: the input here has its own, so that
     * one is only named where it is 1. */
    for (n = 0ul; n < V9X_GA102_VS_INPUTS; ++n) {
        if (input->v[n][3] == 1.0f) {
            desc.ones |= 1ul << n;
        }
    }
    desc.points = with->points;
    desc.fog = with->fog;
    desc.from = V9X_GA102_VS_FROM_SAME;
    /* 0 to 6 of them, by turns, so that each count meets many programs. */
    desc.planes = programs % (V9X_GA102_VS_PLANES + 1ul);
    status = v9x_ga102_vs_build(program_words, PROGRAM_WORDS, program, &desc,
                                &info, &built);
    if (status != V9X_STATUS_OK) {
        printf("FAIL ga102_vs %s: does not translate (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }
    for (n = 0ul; n < V9X_GA102_VS_FIGURE_WORDS; ++n) {
        figures[n] = JUNK;
    }
    for (n = 0ul; n < 5ul && with->points != 0ul; ++n) {
        figures[n] = as_bits(with->point_fig[n]);
    }
    for (n = 0ul; n < 2ul && with->fog != 0ul; ++n) {
        figures[5ul + n] = as_bits(with->fog_fig[n]);
    }
    v9x_ga102_vs_constants(program, &info, (const v9x_u32 (*)[4])c, c_count,
                           figures, table);
    put_planes(&info, desc.planes);

    /* An input with no element, and the w of one whose type has none, are
     * junk: the program must not take them. */
    memset(sim.in, 0xcc, sizeof(sim.in));
    for (n = 0ul; n < V9X_GA102_VS_INPUTS; ++n) {
        for (k = 0ul; k < 4ul && (desc.defaulted & (1ul << n)) == 0ul; ++k) {
            if (k != 3ul || (desc.ones & (1ul << n)) == 0ul) {
                sim.in[V9X_GA102_ATTR_GENERIC(n) / 4ul + k] =
                    as_bits(input->v[n][k]);
            }
        }
    }
    if (with->points != 0ul) {
        at = V9X_GA102_ATTR_GENERIC(info.corner) / 4ul;
        sim.in[at] = (with->corner & 1ul) != 0ul ? ONE : 0ul;
        sim.in[at + 1ul] = (with->corner & 2ul) != 0ul ? ONE : 0ul;
    }
    if (!run_built(name, &built, &info)) {
        return 1u;
    }
    /* A point's centre is not among what it is held to. */
    if (with->points == 0ul &&
        distances_wrong(name, want->pos, desc.planes, tolerance)) {
        return 1u;
    }
    if (compare(name, "oPos", POSITION, want->pos, 4ul, tolerance) != 0u ||
        compare(name, "oFog",
                V9X_GA102_ATTR_GENERIC(V9X_GA102_PS20_IN_FOG) / 4ul,
                &want->fog, 1ul, tolerance) != 0u) {
        return 1u;
    }
    for (n = 0ul; n < V9X_GA102_PS20_IN_FOG; ++n) {
        if (compare(name, n < 2ul ? "oD" : "oT",
                    V9X_GA102_ATTR_GENERIC(n) / 4ul,
                    n < 2ul ? want->d[n] : want->t[n - 2ul], 4ul,
                    tolerance) != 0u) {
            return 1u;
        }
    }
    return 0u;
}

/* ---- The layouts of DirectX 7's and 8's pixel programs. ---- */

/* The program built for give and from, and run on v (null: junk). */
static int run_layout(const char *name, const V9X_SM_PROGRAM *program,
                      const float (*c)[4], v9x_u32 c_count,
                      const float *const *v, v9x_u32 from, v9x_u32 give)
{
    static const v9x_u32 figures[V9X_GA102_VS_FIGURE_WORDS] = { 0ul };
    struct v9x_ga102_vs_desc desc;
    struct v9x_ga102_vs_info info;
    struct v9x_ga102_program built;
    v9x_u32 n;
    v9x_u32 k;

    memset(&desc, 0, sizeof(desc));
    desc.from = from;
    desc.give = give;
    if (v9x_ga102_vs_build(program_words, PROGRAM_WORDS, program, &desc,
                           &info, &built) != V9X_STATUS_OK) {
        printf("FAIL ga102_vs %s: does not translate\n", name);
        return 0;
    }
    v9x_ga102_vs_constants(program, &info, (const v9x_u32 (*)[4])c, c_count,
                           figures, table);
    memset(sim.in, 0xcc, sizeof(sim.in));
    for (n = 0ul; n < V9X_GA102_VS_INPUTS; ++n) {
        for (k = 0ul; k < 4ul && v[n] != 0; ++k) {
            sim.in[V9X_GA102_ATTR_GENERIC(n) / 4ul + k] = as_bits(v[n][k]);
        }
    }
    return run_built(name, &built, &info);
}

#define COLOUR(n) (V9X_GA102_ATTR_GENERIC(n) / 4ul)
#define SET(n) \
    (V9X_GA102_ATTR_GENERIC(V9X_GA102_PS20_IN_TEXTURE + (n)) / 4ul)

static float held(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

/* The components of an output that the program writes, a macro's as its
 * mask says. What a shader leaves unwritten is not Direct3D's to say. */
static v9x_u32 written(const V9X_VS11_PROGRAM *program, v9x_u32 set)
{
    v9x_u32 mask = 0ul;
    v9x_u32 n;

    for (n = 0ul; n < program->count; ++n) {
        if (program->inst[n].dst.file == V9X_VS11_FILE_TEXOUT &&
            program->inst[n].dst.index == set) {
            mask |= program->inst[n].dst.mask;
        }
    }
    return mask;
}

/* The colours, colour 1's alpha being the fog factor where give says. */
static unsigned int compare_colours(const char *name,
                                    const float (*color)[4], float fog,
                                    v9x_u32 give, float tolerance)
{
    float want[2][4];
    v9x_u32 n;
    v9x_u32 c;

    for (n = 0ul; n < 2ul; ++n) {
        for (c = 0ul; c < 4ul; ++c) {
            want[n][c] = held(color[n][c]);
        }
    }
    if ((give & V9X_GA102_VS_GIVE_FOG_ALPHA) != 0ul) {
        want[1][3] = held(fog);
    }
    return compare(name, "colour 0", COLOUR(0ul), want[0], 4ul, tolerance) |
           compare(name, "colour 1", COLOUR(1ul), want[1], 4ul, tolerance);
}

unsigned int v9x_ga102_check_vs11(const char *name,
                                  const V9X_VS11_PROGRAM *program,
                                  const float (*c)[4], const float (*v)[4],
                                  const v9x_u8 *from, v9x_u32 fog,
                                  float tolerance)
{
    static V9X_SM_INST room[V9X_D3D_VS11_SM_INSTS];
    V9X_SM_PROGRAM converted;
    V9X_VS11_OUTPUT want;
    const float *input[V9X_GA102_VS_INPUTS];
    static const char *const setname[4][4] = {
        { "set 0.x", "set 0.y", "set 0.z", "set 0.w" },
        { "set 1.x", "set 1.y", "set 1.z", "set 1.w" },
        { "set 2.x", "set 2.y", "set 2.z", "set 2.w" },
        { "set 3.x", "set 3.y", "set 3.z", "set 3.w" }
    };
    v9x_u32 sets = V9X_GA102_VS_FROM_SAME & ~0xfffful;
    v9x_u32 give;
    v9x_u32 way;
    v9x_u32 n;

    if (program->version > 0x0101ul) {
        return 0u;
    }
    converted.inst = room;
    converted.room = V9X_D3D_VS11_SM_INSTS;
    if (v9x_d3d_vs11_sm(program, &converted) != V9X_STATUS_OK) {
        printf("FAIL ga102_vs %s: does not convert\n", name);
        return 1u;
    }
    for (n = 0ul; n < V9X_GA102_VS_INPUTS; ++n) {
        input[n] = v[n];
    }
    for (n = 0ul; n < 4ul; ++n) {
        sets |= (v9x_u32)(from[n] & 7u) << (4ul * n);
    }
    v9x_vs11_run(program, c, v, &want);
    /* Each layout, then again with the sets in another order. */
    for (way = 0ul; way < 8ul; ++way) {
        give = way & 3ul;
        if (way == 4ul) {
            sets = (sets & ~0xfffful) | ((sets >> 4) & 0xffful) |
                   ((sets & 0xful) << 12);
        }
        if (((give & V9X_GA102_VS_GIVE_FOG_ALPHA) != 0ul) != (fog != 0ul)) {
            continue;
        }
        if (!run_layout(name, &converted, c, V9X_VS11_CONSTANTS, input, sets,
                        give) ||
            compare(name, "oPos", POSITION, want.position, 4ul,
                    tolerance) != 0u ||
            compare_colours(name, (const float (*)[4])want.color, want.fog,
                            give, tolerance) != 0u) {
            return 1u;
        }
        for (n = 0ul; n < 4ul; ++n) {
            const float *set = want.texture[(sets >> (4ul * n)) & 7ul];

            v9x_u32 mask = written(program, (sets >> (4ul * n)) & 7ul);
            v9x_u32 at = SET(n);
            v9x_u32 k;

            if ((give & V9X_GA102_VS_GIVE_PAIRS) != 0ul) {
                mask = n < 2ul ? mask & 3ul : 0ul;
                at = SET(0ul) + 2ul * n;
            }
            for (k = 0ul; k < 4ul; ++k) {
                if ((mask & (1ul << k)) != 0ul &&
                    compare(name, setname[n][k], at + k, set + k, 1ul,
                            tolerance)) {
                    return 1u;
                }
            }
        }
    }
    return 0u;
}

unsigned int v9x_ga102_check_fixed(const char *name,
                                   const V9X_SM_PROGRAM *program,
                                   const float (*c)[4], v9x_u32 c_count,
                                   const struct v9x_ga102_fixed_case *with,
                                   float tolerance)
{
    v9x_u32 give;
    v9x_u32 n;

    for (give = 0ul; give < 4ul; ++give) {
        if (!run_layout(name, program, c, c_count, with->input,
                        V9X_GA102_VS_FROM_SAME, give) ||
            compare(name, "oPos", POSITION, with->clip, 4ul,
                    tolerance) != 0u ||
            compare_colours(name, with->color, *with->fog, give,
                            tolerance) != 0u) {
            return 1u;
        }
        for (n = 0ul; n < with->sets; ++n) {
            if ((give & V9X_GA102_VS_GIVE_PAIRS) == 0ul) {
                if (compare(name, "set", SET(n), with->texture[n], 4ul,
                            tolerance)) {
                    return 1u;
                }
            } else if (n < 2ul &&
                       compare(name, "pair", SET(0ul) + 2ul * n,
                               with->texture[n], 2ul, tolerance)) {
                return 1u;
            }
        }
    }
    return 0u;
}

/* ---- This translator's own. ---- */

#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define XYZW    0xe4ul
#define REL     0x00002000ul
#define VS_1_1  0xfffe0101ul
#define VS_2_0  0xfffe0200ul
#define END     0x0000fffful

static V9X_SM_INST parsed[256];

static int parse(V9X_SM_PROGRAM *program, const v9x_u32 *tokens,
                 v9x_u32 count)
{
    v9x_u32 where;

    memset(program, 0, sizeof(*program));
    program->inst = parsed;
    program->room = sizeof(parsed) / sizeof(parsed[0]);
    return v9x_sm_parse(tokens, count, program, &where) == V9X_SM_OK;
}

static v9x_status build(const v9x_u32 *tokens, v9x_u32 count,
                        const struct v9x_ga102_vs_desc *desc,
                        struct v9x_ga102_vs_info *info)
{
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;

    if (!parse(&program, tokens, count)) {
        CHECK(!"does not parse");
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_ga102_vs_build(program_words, PROGRAM_WORDS, &program, desc,
                              info, &built);
}

/* The rows kept for a source: the same register by another component of a0,
 * and by the same one after a0 has changed, is another row. */
static void test_kept_rows(void)
{
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define ADDRESS(component) SRC(V9X_SM_FILE_ADDR, 0, (component) * 0x55ul)
    static const v9x_u32 t[] = {
        VS_2_0,
        OP(V9X_SM_OP_MOVA, 2), DST(V9X_SM_FILE_ADDR, 0, 3),
            SRC(V9X_SM_FILE_CONST, 0, XYZW),
        OP(V9X_SM_OP_MOV, 3), DST(V9X_SM_FILE_RASTOUT, 0, 15),
            SRC(V9X_SM_FILE_CONST, 2, XYZW) | REL, ADDRESS(0),
        OP(V9X_SM_OP_MOV, 3), DST(V9X_SM_FILE_OUTPUT, 0, 15),
            SRC(V9X_SM_FILE_CONST, 2, XYZW) | REL, ADDRESS(1),
        OP(V9X_SM_OP_MOVA, 2), DST(V9X_SM_FILE_ADDR, 0, 2),
            SRC(V9X_SM_FILE_CONST, 1, XYZW),
        OP(V9X_SM_OP_MOV, 3), DST(V9X_SM_FILE_OUTPUT, 1, 15),
            SRC(V9X_SM_FILE_CONST, 2, XYZW) | REL, ADDRESS(1),
        END
    };
    static const struct v9x_ts_vs_case plain = { 0ul, 0ul, 0ul, 0, 0ul, 0 };
    static float c[12][4];
    V9X_SM_VS_OUTPUT want;
    V9X_SM_VS_INPUT input;
    V9X_SM_CONSTANTS k;
    V9X_SM_PROGRAM program;
    v9x_u32 n;

    for (n = 0ul; n < 48ul; ++n) {
        c[n / 4ul][n % 4ul] = (float)(long)n;
    }
    c[0][0] = 3.0f;
    c[0][1] = 5.0f;
    c[1][1] = 7.0f;
    memset(&input, 0, sizeof(input));
    memset(&k, 0, sizeof(k));
    k.c = (const float (*)[4])c;
    k.c_count = 12ul;
    CHECK(parse(&program, t, sizeof(t) / sizeof(t[0])));
    CHECK(v9x_sm_run_vs(&program, &k, &input, &want) == V9X_SM_OK);
    CHECK(want.pos[0] == 20.0f && want.t[0][0] == 28.0f &&
          want.t[1][0] == 36.0f);
    failures += v9x_ga102_check_vs("kept rows", &program,
                                   (const float (*)[4])c, 12ul, &input,
                                   &want, &plain, 0.0f);
}

/* How much of the table a program needs: what a draw copies. */
static void test_rows(void)
{
    static const v9x_u32 none[] = {
        VS_1_1, V9X_SM_OP_MOV, DST(V9X_SM_FILE_RASTOUT, 0, 15),
        SRC(V9X_SM_FILE_INPUT, 3, XYZW), END
    };
    static const v9x_u32 matrix[] = {
        VS_1_1, V9X_SM_OP_M4X4, DST(V9X_SM_FILE_RASTOUT, 0, 15),
        SRC(V9X_SM_FILE_INPUT, 0, XYZW), SRC(V9X_SM_FILE_CONST, 9, XYZW), END
    };
    static const v9x_u32 relative[] = {
        VS_1_1, V9X_SM_OP_MOV, DST(V9X_SM_FILE_ADDR, 0, 1),
        SRC(V9X_SM_FILE_INPUT, 1, XYZW),
        V9X_SM_OP_MOV, DST(V9X_SM_FILE_RASTOUT, 0, 15),
        SRC(V9X_SM_FILE_CONST, 5, XYZW) | REL, END
    };
    struct v9x_ga102_vs_desc desc;
    struct v9x_ga102_vs_info info;

    memset(&desc, 0, sizeof(desc));
    desc.from = V9X_GA102_VS_FROM_SAME;
    CHECK(build(none, 5ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.inputs == 8ul && info.rows == 1ul &&
          info.corner == V9X_GA102_VS_NO_CORNER);
    CHECK(build(matrix, 6ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.inputs == 1ul && info.rows == 13ul && info.figures == 13ul);
    CHECK(build(relative, 8ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.rows == 256ul);
    /* The figures come after, and a point's corner in the first input that
     * the program does not read. */
    desc.points = V9X_GA102_VS_POINTS;
    CHECK(build(matrix, 6ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.rows == 15ul && info.figures == 13ul && info.corner == 1ul);
    desc.points = 0ul;
    desc.fog = V9X_GA102_VS_FOG_LINEAR;
    CHECK(build(relative, 8ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.rows == 258ul && info.figures == 256ul);
    /* The planes last, and the table full; without figures, where they
     * would be. */
    desc.planes = V9X_GA102_VS_PLANES;
    CHECK(build(relative, 8ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.rows == 264ul && info.figures == 256ul &&
          info.planes == 258ul &&
          info.rows * 4ul == V9X_GA102_VS_TABLE_WORDS);
    desc.fog = 0ul;
    CHECK(build(none, 5ul, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.rows == 6ul && info.planes == 0ul);
    desc.planes = V9X_GA102_VS_PLANES + 1ul;
    CHECK(build(none, 5ul, &desc, &info) == V9X_STATUS_UNSUPPORTED);
}

static void test_refused(void)
{
    static const v9x_u32 vs3[] = { 0xfffe0300ul, END };
    static const v9x_u32 ps2[] = { 0xffff0200ul, END };
    /* rep i0, endrep: flow control left in. */
    static const v9x_u32 flow[] = {
        VS_2_0, V9X_SM_OP_REP | 0x01000000ul,
        SRC(V9X_SM_FILE_CONSTINT, 0, XYZW), V9X_SM_OP_ENDREP, END
    };
    static v9x_u32 all[2ul + 16ul * 4ul + 1ul];
    struct v9x_ga102_vs_desc desc;
    struct v9x_ga102_vs_info info;
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;
    v9x_u32 used = 0ul;
    v9x_u32 n;

    memset(&desc, 0, sizeof(desc));
    desc.from = V9X_GA102_VS_FROM_SAME;
    CHECK(build(vs3, 2ul, &desc, &info) == V9X_STATUS_UNSUPPORTED);
    CHECK(build(ps2, 2ul, &desc, &info) == V9X_STATUS_UNSUPPORTED);
    CHECK(build(flow, 5ul, &desc, &info) == V9X_STATUS_UNSUPPORTED);
    /* All sixteen inputs read, and no attribute left for a point. */
    all[used++] = VS_1_1;
    for (n = 0ul; n < 16ul; ++n) {
        all[used++] = V9X_SM_OP_ADD;
        all[used++] = DST(V9X_SM_FILE_RASTOUT, 0, 15);
        all[used++] = SRC(V9X_SM_FILE_INPUT, n, XYZW);
        all[used++] = SRC(V9X_SM_FILE_INPUT, 0, XYZW);
    }
    all[used++] = END;
    CHECK(build(all, used, &desc, &info) == V9X_STATUS_OK);
    CHECK(info.inputs == 0xfffful);
    desc.points = V9X_GA102_VS_POINTS;
    CHECK(build(all, used, &desc, &info) == V9X_STATUS_UNSUPPORTED);
    desc.points = 0ul;
    CHECK(parse(&program, all, used));
    CHECK(v9x_ga102_vs_build(program_words, 100ul, &program, &desc, &info,
                             &built) == V9X_STATUS_INSUFFICIENT_MEMORY);
}

unsigned int v9x_run_ga102_vs_tests(void)
{
    failures = 0u;
    CHECK(programs > 1500ul);       /* the others' came first */
    test_kept_rows();
    test_rows();
    test_refused();
    printf("INFO ga102_vs: %lu programs; at most %lu words, %lu registers\n",
           (unsigned long)programs, (unsigned long)most_words,
           (unsigned long)most_registers);
    return failures;
}
